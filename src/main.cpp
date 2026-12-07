#include <sqlite3.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/crypto.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace storeapp {

// ----------------------------- MODELS ----------------------------------

class Product {
public:
    Product(int id, std::string name, std::string category,
            long long pricePaise, int stock)
        : id_(id), name_(std::move(name)), category_(std::move(category)),
          pricePaise_(pricePaise), stock_(stock) {}

    int id() const { return id_; }
    const std::string& name() const { return name_; }
    const std::string& category() const { return category_; }
    long long pricePaise() const { return pricePaise_; }
    int stock() const { return stock_; }

private:
    int id_;
    std::string name_;
    std::string category_;
    long long pricePaise_;
    int stock_;
};

class User {
public:
    User(std::string username, std::string role)
        : username_(std::move(username)), role_(std::move(role)) {}

    const std::string& username() const { return username_; }
    const std::string& role() const { return role_; }
    bool isAdmin() const { return role_ == "admin"; }

private:
    std::string username_;
    std::string role_;
};

class Cart {
public:
    bool empty() const { return quantities_.empty(); }
    const std::map<int, int>& items() const { return quantities_; }

    void add(int productId, int quantity) { quantities_[productId] += quantity; }
    void setQuantity(int productId, int quantity) {
        if (quantity <= 0) quantities_.erase(productId);
        else quantities_[productId] = quantity;
    }
    void remove(int productId) { quantities_.erase(productId); }
    void clear() { quantities_.clear(); }

private:
    std::map<int, int> quantities_;
};

struct OrderItem {
    std::string productName;
    int quantity{};
    long long unitPricePaise{};
};

class Order {
public:
    Order(int id, std::string date, long long subtotal, long long discount,
          long long shipping, long long total, std::string coupon)
        : id_(id), date_(std::move(date)), subtotal_(subtotal),
          discount_(discount), shipping_(shipping), total_(total),
          coupon_(std::move(coupon)) {}

    int id() const { return id_; }
    const std::string& date() const { return date_; }
    long long subtotal() const { return subtotal_; }
    long long discount() const { return discount_; }
    long long shipping() const { return shipping_; }
    long long total() const { return total_; }
    const std::string& coupon() const { return coupon_; }

private:
    int id_;
    std::string date_;
    long long subtotal_;
    long long discount_;
    long long shipping_;
    long long total_;
    std::string coupon_;
};

// -------------------------- INPUT / DISPLAY -----------------------------

std::string readLine(const std::string& prompt) {
    std::cout << prompt;
    std::string value;
    if (!std::getline(std::cin, value)) return {};
    return value;
}

int readInt(const std::string& prompt, int minimum, int maximum) {
    while (true) {
        const std::string line = readLine(prompt);
        std::stringstream input(line);
        int value{};
        char extra{};
        if ((input >> value) && !(input >> extra) && value >= minimum && value <= maximum)
            return value;
        std::cout << "Enter a whole number between " << minimum << " and " << maximum << ".\n";
    }
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

std::string upper(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return value;
}

bool validUsername(const std::string& username) {
    if (username.size() < 3 || username.size() > 24) return false;
    return std::all_of(username.begin(), username.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '_' || c == '-';
    });
}

void printMoney(long long paise) {
    std::cout << "Rs. " << paise / 100 << '.' << std::setw(2)
              << std::setfill('0') << paise % 100 << std::setfill(' ');
}

std::string moneyString(long long paise) {
    std::ostringstream out;
    out << "Rs. " << paise / 100 << '.' << std::setw(2)
        << std::setfill('0') << paise % 100;
    return out.str();
}

long long readWholeRupees(const std::string& prompt, long long minimum,
                          long long maximum) {
    while (true) {
        const std::string line = readLine(prompt);
        std::stringstream input(line);
        long long value{};
        char extra{};
        if ((input >> value) && !(input >> extra) && value >= minimum && value <= maximum)
            return value * 100;
        std::cout << "Enter an amount in whole rupees between Rs. " << minimum
                  << " and Rs. " << maximum << ".\n";
    }
}

// -------------------------- SQLITE WRAPPER ------------------------------

class Statement {
public:
    Statement(sqlite3* db, const std::string& sql) : statement_(nullptr) {
        if (sqlite3_prepare_v2(db, sql.c_str(), -1, &statement_, nullptr) != SQLITE_OK)
            throw std::runtime_error("SQL prepare failed: " + std::string(sqlite3_errmsg(db)));
    }
    ~Statement() { if (statement_) sqlite3_finalize(statement_); }
    Statement(const Statement&) = delete;
    Statement& operator=(const Statement&) = delete;

    void bind(int index, const std::string& value) {
        if (sqlite3_bind_text(statement_, index, value.c_str(), -1, SQLITE_TRANSIENT) != SQLITE_OK)
            fail("Could not bind text");
    }
    void bind(int index, int value) {
        if (sqlite3_bind_int(statement_, index, value) != SQLITE_OK) fail("Could not bind integer");
    }
    void bind(int index, long long value) {
        if (sqlite3_bind_int64(statement_, index, static_cast<sqlite3_int64>(value)) != SQLITE_OK)
            fail("Could not bind 64-bit integer");
    }
    bool step() {
        const int result = sqlite3_step(statement_);
        if (result == SQLITE_ROW) return true;
        if (result == SQLITE_DONE) return false;
        fail("SQL execution failed");
        return false;
    }
    int intColumn(int index) const { return sqlite3_column_int(statement_, index); }
    double doubleColumn(int index) const { return sqlite3_column_double(statement_, index); }
    long long int64Column(int index) const {
        return static_cast<long long>(sqlite3_column_int64(statement_, index));
    }
    std::string textColumn(int index) const {
        const auto* value = sqlite3_column_text(statement_, index);
        return value ? reinterpret_cast<const char*>(value) : "";
    }

private:
    sqlite3_stmt* statement_;
    [[noreturn]] void fail(const std::string& message) const {
        throw std::runtime_error(message + ": " + sqlite3_errmsg(sqlite3_db_handle(statement_)));
    }
};

class Database {
public:
    explicit Database(const std::string& filename) : db_(nullptr) {
        const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX;
        if (sqlite3_open_v2(filename.c_str(), &db_, flags, nullptr) != SQLITE_OK) {
            const std::string error = db_ ? sqlite3_errmsg(db_) : "unknown SQLite error";
            if (db_) sqlite3_close(db_);
            db_ = nullptr;
            throw std::runtime_error("Cannot open database: " + error);
        }
        sqlite3_busy_timeout(db_, 5000);
        execute("PRAGMA foreign_keys = ON;");
        execute("PRAGMA journal_mode = WAL;");
        createSchema();
    }

    ~Database() { if (db_) sqlite3_close(db_); }
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    sqlite3* handle() const { return db_; }

    void execute(const std::string& sql) {
        char* error = nullptr;
        if (sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &error) != SQLITE_OK) {
            const std::string message = error ? error : sqlite3_errmsg(db_);
            sqlite3_free(error);
            throw std::runtime_error("SQLite error: " + message);
        }
    }

    long long lastInsertId() const { return sqlite3_last_insert_rowid(db_); }

private:
    sqlite3* db_;

    void createSchema() {
        execute(R"SQL(
            CREATE TABLE IF NOT EXISTS users (
                username TEXT PRIMARY KEY COLLATE NOCASE,
                salt TEXT NOT NULL,
                password_hash TEXT NOT NULL,
                role TEXT NOT NULL DEFAULT 'customer' CHECK(role IN ('customer','admin')),
                created_at TEXT NOT NULL DEFAULT (datetime('now','localtime'))
            );
            CREATE TABLE IF NOT EXISTS products (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL,
                category TEXT NOT NULL,
                price_paise INTEGER NOT NULL CHECK(price_paise > 0),
                stock INTEGER NOT NULL CHECK(stock >= 0)
            );
            CREATE TABLE IF NOT EXISTS orders (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                username TEXT NOT NULL REFERENCES users(username),
                created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')),
                subtotal_paise INTEGER NOT NULL,
                discount_paise INTEGER NOT NULL,
                shipping_paise INTEGER NOT NULL,
                total_paise INTEGER NOT NULL,
                coupon TEXT NOT NULL DEFAULT ''
            );
            CREATE TABLE IF NOT EXISTS order_items (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                order_id INTEGER NOT NULL REFERENCES orders(id) ON DELETE CASCADE,
                product_id INTEGER REFERENCES products(id) ON DELETE SET NULL,
                product_name TEXT NOT NULL,
                quantity INTEGER NOT NULL CHECK(quantity > 0),
                unit_price_paise INTEGER NOT NULL CHECK(unit_price_paise > 0)
            );
            CREATE TABLE IF NOT EXISTS saved_cart (
                username TEXT NOT NULL REFERENCES users(username) ON DELETE CASCADE,
                product_id INTEGER NOT NULL REFERENCES products(id) ON DELETE CASCADE,
                quantity INTEGER NOT NULL CHECK(quantity > 0),
                PRIMARY KEY(username, product_id)
            );
            CREATE TABLE IF NOT EXISTS wishlists (
                username TEXT NOT NULL REFERENCES users(username) ON DELETE CASCADE,
                product_id INTEGER NOT NULL REFERENCES products(id) ON DELETE CASCADE,
                created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')),
                PRIMARY KEY(username, product_id)
            );
            CREATE TABLE IF NOT EXISTS product_ratings (
                username TEXT NOT NULL REFERENCES users(username) ON DELETE CASCADE,
                product_id INTEGER NOT NULL REFERENCES products(id) ON DELETE CASCADE,
                rating INTEGER NOT NULL CHECK(rating BETWEEN 1 AND 5),
                created_at TEXT NOT NULL DEFAULT (datetime('now','localtime')),
                PRIMARY KEY(username, product_id)
            );
            CREATE INDEX IF NOT EXISTS idx_products_category ON products(category);
            CREATE INDEX IF NOT EXISTS idx_orders_username ON orders(username);
            CREATE INDEX IF NOT EXISTS idx_order_items_order ON order_items(order_id);
            CREATE INDEX IF NOT EXISTS idx_ratings_product ON product_ratings(product_id);
        )SQL");
    }
};

// ---------------------- PASSWORD HASHING --------------------------------

class PasswordHasher {
public:
    static constexpr int iterations = 250000;
    static constexpr int saltBytes = 16;
    static constexpr int hashBytes = 32;

    static std::string makeSalt() {
        unsigned char bytes[saltBytes];
        if (RAND_bytes(bytes, sizeof(bytes)) != 1)
            throw std::runtime_error("Secure random salt generation failed.");
        return toHex(bytes, sizeof(bytes));
    }

    static std::string hash(const std::string& password, const std::string& saltHex) {
        const std::vector<unsigned char> salt = fromHex(saltHex);
        if (salt.size() != saltBytes) throw std::runtime_error("Invalid password salt.");
        unsigned char output[hashBytes];
        if (PKCS5_PBKDF2_HMAC(password.c_str(), static_cast<int>(password.size()),
                              salt.data(), static_cast<int>(salt.size()), iterations,
                              EVP_sha256(), hashBytes, output) != 1)
            throw std::runtime_error("Password hashing failed.");
        return toHex(output, sizeof(output));
    }

    static bool verify(const std::string& password, const std::string& saltHex,
                       const std::string& expectedHash) {
        const std::string actual = hash(password, saltHex);
        if (actual.size() != expectedHash.size()) return false;
        return CRYPTO_memcmp(actual.data(), expectedHash.data(), actual.size()) == 0;
    }

private:
    static std::string toHex(const unsigned char* data, std::size_t size) {
        static const char digits[] = "0123456789abcdef";
        std::string output;
        output.reserve(size * 2);
        for (std::size_t i = 0; i < size; ++i) {
            output.push_back(digits[data[i] >> 4]);
            output.push_back(digits[data[i] & 0x0f]);
        }
        return output;
    }

    static std::vector<unsigned char> fromHex(const std::string& input) {
        if (input.size() % 2 != 0) throw std::runtime_error("Invalid hexadecimal value.");
        std::vector<unsigned char> output;
        output.reserve(input.size() / 2);
        auto digit = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        };
        for (std::size_t i = 0; i < input.size(); i += 2) {
            const int hi = digit(input[i]);
            const int lo = digit(input[i + 1]);
            if (hi < 0 || lo < 0) throw std::runtime_error("Invalid hexadecimal value.");
            output.push_back(static_cast<unsigned char>((hi << 4) | lo));
        }
        return output;
    }
};

// ------------------------------ STORE -----------------------------------

class Store {
public:
    explicit Store(const std::string& databaseFile) : database_(databaseFile) {
        seedProducts();
    }

    void run() {
        while (true) {
            std::cout << "\n+======================================================+\n"
                      << "|                 C++ ONLINE STORE                    |\n"
                      << "+======================================================+\n"
                      << "  Browse the catalogue, then sign in to shop.\n\n"
                      << "  1. Browse products\n"
                      << "  2. Create customer account\n"
                      << "  3. Login\n"
                      << "  0. Exit\n";
            const int choice = readInt("Choose an option: ", 0, 3);
            if (choice == 0) {
                std::cout << "Goodbye. Your data is saved in store.db.\n";
                return;
            }
            if (choice == 1) showProducts();
            if (choice == 2) registerAccount();
            if (choice == 3) {
                auto user = login();
                if (user) customerSession(*user);
            }
        }
    }

    void createAdminFromCommand() {
        std::cout << "Create the first administrator account.\n";
        {
            Statement check(database_.handle(), "SELECT COUNT(*) FROM users WHERE role='admin'");
            check.step();
            if (check.intColumn(0) > 0) {
                std::cout << "An administrator account already exists.\n";
                return;
            }
        }
        const std::string username = readLine("Admin username (3-24 letters/numbers/_/-): ");
        if (!validUsername(username)) {
            std::cout << "Invalid username.\n";
            return;
        }
        const std::string password = readLine("Admin password (at least 10 characters): ");
        const std::string confirm = readLine("Confirm password: ");
        if (password.size() < 10 || password != confirm) {
            std::cout << "Passwords must match and contain at least 10 characters.\n";
            return;
        }
        const std::string salt = PasswordHasher::makeSalt();
        const std::string hash = PasswordHasher::hash(password, salt);
        Statement insert(database_.handle(),
            "INSERT INTO users(username,salt,password_hash,role) VALUES(?,?,?,'admin')");
        insert.bind(1, username);
        insert.bind(2, salt);
        insert.bind(3, hash);
        insert.step();
        std::cout << "Administrator account created. Run the store normally to log in.\n";
    }

private:
    Database database_;

    void seedProducts() {
        Statement count(database_.handle(), "SELECT COUNT(*) FROM products");
        count.step();
        if (count.intColumn(0) != 0) return;

        database_.execute("BEGIN IMMEDIATE");
        try {
            const std::vector<Product> defaults = {
                Product(0, "Laptop", "Electronics", 5500000, 5),
                Product(0, "Wireless Headphones", "Electronics", 249900, 12),
                Product(0, "Mechanical Keyboard", "Accessories", 399900, 8),
                Product(0, "Wireless Mouse", "Accessories", 79900, 20),
                Product(0, "27-inch Monitor", "Electronics", 1499900, 6),
                Product(0, "Notebook Set", "Stationery", 29900, 35),
                Product(0, "Backpack", "Accessories", 129900, 14)
            };
            for (const Product& product : defaults) {
                Statement one(database_.handle(),
                    "INSERT INTO products(name,category,price_paise,stock) VALUES(?,?,?,?)");
                one.bind(1, product.name());
                one.bind(2, product.category());
                one.bind(3, product.pricePaise());
                one.bind(4, product.stock());
                one.step();
            }
            database_.execute("COMMIT");
        } catch (...) {
            database_.execute("ROLLBACK");
            throw;
        }
    }

    void registerAccount() {
        const std::string username = readLine("Choose username: ");
        if (!validUsername(username)) {
            std::cout << "Username must be 3-24 characters and use only letters, numbers, _ or -.\n";
            return;
        }
        const std::string password = readLine("Choose password (at least 8 characters): ");
        const std::string confirm = readLine("Confirm password: ");
        if (password.size() < 8 || password != confirm) {
            std::cout << "Passwords must match and contain at least 8 characters.\n";
            return;
        }
        try {
            const std::string salt = PasswordHasher::makeSalt();
            const std::string hash = PasswordHasher::hash(password, salt);
            Statement insert(database_.handle(),
                "INSERT INTO users(username,salt,password_hash,role) VALUES(?,?,?,'customer')");
            insert.bind(1, username);
            insert.bind(2, salt);
            insert.bind(3, hash);
            insert.step();
            std::cout << "Account created. You can now log in.\n";
        } catch (const std::exception& error) {
            const std::string message = error.what();
            if (message.find("UNIQUE") != std::string::npos)
                std::cout << "That username is already taken.\n";
            else throw;
        }
    }

    std::unique_ptr<User> login() {
        const std::string username = readLine("Username: ");
        const std::string password = readLine("Password: ");
        Statement query(database_.handle(),
            "SELECT username,salt,password_hash,role FROM users WHERE username=? COLLATE NOCASE");
        query.bind(1, username);
        if (!query.step() || !PasswordHasher::verify(password, query.textColumn(1), query.textColumn(2))) {
            std::cout << "Invalid username or password.\n";
            return nullptr;
        }
        std::cout << "Welcome, " << query.textColumn(0) << "!\n";
        return std::make_unique<User>(query.textColumn(0), query.textColumn(3));
    }

    bool getProduct(int id, Product& product) {
        Statement query(database_.handle(),
            "SELECT id,name,category,price_paise,stock FROM products WHERE id=?");
        query.bind(1, id);
        if (!query.step()) return false;
        product = Product(query.intColumn(0), query.textColumn(1), query.textColumn(2),
                          query.int64Column(3), query.intColumn(4));
        return true;
    }

    void showProducts(const std::string& searchTerm = "", bool sortByPrice = false,
                      const std::string& category = "", long long minPrice = -1,
                      long long maxPrice = -1, const User* user = nullptr,
                      bool wishlistOnly = false) {
        std::vector<std::string> terms;
        std::istringstream search(searchTerm);
        std::string term;
        while (search >> term) terms.push_back(term);

        std::string sql =
            "SELECT p.id,p.name,p.category,p.price_paise,p.stock,"
            "COALESCE((SELECT AVG(rating) FROM product_ratings r WHERE r.product_id=p.id),0),"
            "(SELECT COUNT(*) FROM product_ratings r WHERE r.product_id=p.id) "
            "FROM products p WHERE 1=1";
        for (std::size_t i = 0; i < terms.size(); ++i)
            sql += " AND (p.name LIKE ? COLLATE NOCASE OR p.category LIKE ? COLLATE NOCASE "
                   "OR CAST(p.id AS TEXT) LIKE ?)";
        if (!category.empty()) sql += " AND p.category=? COLLATE NOCASE";
        if (minPrice >= 0) sql += " AND p.price_paise>=?";
        if (maxPrice >= 0) sql += " AND p.price_paise<=?";
        if (wishlistOnly) sql += " AND EXISTS (SELECT 1 FROM wishlists w WHERE w.product_id=p.id AND w.username=?)";
        sql += sortByPrice ? " ORDER BY p.price_paise ASC,p.name COLLATE NOCASE" : " ORDER BY p.id ASC";
        Statement query(database_.handle(), sql);
        int parameter = 1;
        for (const std::string& word : terms) {
            const std::string pattern = "%" + word + "%";
            query.bind(parameter++, pattern);
            query.bind(parameter++, pattern);
            query.bind(parameter++, pattern);
        }
        if (!category.empty()) query.bind(parameter++, category);
        if (minPrice >= 0) query.bind(parameter++, minPrice);
        if (maxPrice >= 0) query.bind(parameter++, maxPrice);
        if (wishlistOnly && user) query.bind(parameter++, user->username());

        std::cout << "\n+-------------------------- STORE CATALOGUE --------------------------+\n";
        std::cout << std::left << std::setw(5) << "ID" << std::setw(28) << "Product"
                  << std::setw(18) << "Category" << std::right << std::setw(13)
                  << "Price" << std::setw(12) << "Stock" << std::setw(13) << "Rating\n";
        std::cout << std::string(89, '-') << '\n';
        bool found = false;
        while (query.step()) {
            found = true;
            const int stock = query.intColumn(4);
            std::string stockLabel = stock == 0 ? "OUT" :
                (stock < 5 ? "LOW (" + std::to_string(stock) + ")" : std::to_string(stock));
            std::ostringstream rating;
            if (query.intColumn(6) == 0) rating << "New";
            else rating << std::fixed << std::setprecision(1) << query.doubleColumn(5)
                        << " (" << query.intColumn(6) << ")";
            std::cout << std::left << std::setw(5) << query.intColumn(0)
                      << std::setw(28) << query.textColumn(1).substr(0, 26)
                      << std::setw(18) << query.textColumn(2).substr(0, 16)
                      << std::right << std::setw(13) << moneyString(query.int64Column(3))
                      << std::setw(12) << stockLabel << std::setw(13) << rating.str() << '\n';
        }
        if (!found) std::cout << "No matching products. Try another search or filter.\n";
        std::cout << std::string(89, '-') << '\n'
                  << "Stock marked LOW has fewer than 5 units. Rating is average (number of ratings).\n";
    }

    void showCategories() {
        Statement query(database_.handle(), "SELECT DISTINCT category FROM products ORDER BY category");
        std::cout << "\nCategories:\n";
        while (query.step()) std::cout << " - " << query.textColumn(0) << '\n';
    }

    void loadCart(const User& user, Cart& cart) {
        Statement query(database_.handle(),
            "SELECT product_id,quantity FROM saved_cart WHERE username=?");
        query.bind(1, user.username());
        while (query.step()) cart.setQuantity(query.intColumn(0), query.intColumn(1));
    }

    void saveCartItem(const User& user, int productId, int quantity) {
        Statement save(database_.handle(),
            "INSERT INTO saved_cart(username,product_id,quantity) VALUES(?,?,?) "
            "ON CONFLICT(username,product_id) DO UPDATE SET quantity=excluded.quantity");
        save.bind(1, user.username());
        save.bind(2, productId);
        save.bind(3, quantity);
        save.step();
    }

    void removeSavedCartItem(const User& user, int productId) {
        Statement remove(database_.handle(),
            "DELETE FROM saved_cart WHERE username=? AND product_id=?");
        remove.bind(1, user.username());
        remove.bind(2, productId);
        remove.step();
    }

    void clearSavedCart(const User& user) {
        Statement clear(database_.handle(), "DELETE FROM saved_cart WHERE username=?");
        clear.bind(1, user.username());
        clear.step();
    }

    void addToCart(const User& user, Cart& cart) {
        showProducts();
        const int id = readInt("Product ID to add: ", 1, 1000000000);
        const int quantity = readInt("Quantity: ", 1, 100000);
        Product product(0, "", "", 1, 0);
        if (!getProduct(id, product)) {
            std::cout << "Product not found.\n";
            return;
        }
        const int alreadyInCart = cart.items().count(id) ? cart.items().at(id) : 0;
        if (quantity > product.stock() - alreadyInCart) {
            std::cout << "Not enough stock. Available to add: "
                      << std::max(0, product.stock() - alreadyInCart) << '\n';
            return;
        }
        cart.add(id, quantity);
        saveCartItem(user, id, cart.items().at(id));
        std::cout << "Added " << quantity << " x " << product.name() << " to cart.\n";
    }

    void viewCart(const Cart& cart) {
        std::cout << "\n---------------- YOUR CART ----------------\n";
        if (cart.empty()) {
            std::cout << "Your cart is empty.\n";
            return;
        }
        long long subtotal = 0;
        for (const auto& entry : cart.items()) {
            Product product(0, "", "", 1, 0);
            if (!getProduct(entry.first, product)) continue;
            const long long lineTotal = product.pricePaise() * entry.second;
            subtotal += lineTotal;
            std::cout << product.name() << " x " << entry.second << " = "
                      << moneyString(lineTotal) << '\n';
        }
        std::cout << "Subtotal: " << moneyString(subtotal) << '\n';
        std::cout << "Shipping: " << (subtotal >= 200000 ? "FREE" : "Rs. 99.00") << '\n';
    }

    void manageCart(const User& user, Cart& cart) {
        if (cart.empty()) {
            std::cout << "Your cart is empty.\n";
            return;
        }
        viewCart(cart);
        std::cout << "1. Change quantity\n2. Remove item\n0. Back\n";
        const int choice = readInt("Choose: ", 0, 2);
        if (choice == 0) return;
        const int id = readInt("Product ID: ", 1, 1000000000);
        auto item = cart.items().find(id);
        if (item == cart.items().end()) {
            std::cout << "That product is not in your cart.\n";
            return;
        }
        if (choice == 2) {
            cart.remove(id);
            removeSavedCartItem(user, id);
            std::cout << "Item removed.\n";
            return;
        }
        const int quantity = readInt("New quantity (0 removes item): ", 0, 100000);
        if (quantity == 0) {
            cart.remove(id);
            removeSavedCartItem(user, id);
            std::cout << "Item removed.\n";
            return;
        }
        Product product(0, "", "", 1, 0);
        if (!getProduct(id, product) || quantity > product.stock()) {
            std::cout << "Quantity exceeds current stock.\n";
            return;
        }
        cart.setQuantity(id, quantity);
        saveCartItem(user, id, quantity);
        std::cout << "Cart updated.\n";
    }

    void wishlistMenu(const User& user) {
        while (true) {
            std::cout << "\n+---------------------- YOUR WISHLIST ----------------------+\n"
                      << "  1. View saved products\n"
                      << "  2. Add a product\n"
                      << "  3. Remove a product\n"
                      << "  0. Back\n";
            const int choice = readInt("Choose an option: ", 0, 3);
            if (choice == 0) return;
            if (choice == 1) {
                showProducts("", false, "", -1, -1, &user, true);
                continue;
            }
            showProducts("", false, "", -1, -1, &user, choice == 3);
            const int id = readInt("Product ID: ", 1, 1000000000);
            Product product(0, "", "", 1, 0);
            if (!getProduct(id, product)) {
                std::cout << "Product not found.\n";
                continue;
            }
            if (choice == 2) {
                Statement save(database_.handle(),
                    "INSERT INTO wishlists(username,product_id) VALUES(?,?) "
                    "ON CONFLICT(username,product_id) DO NOTHING");
                save.bind(1, user.username());
                save.bind(2, id);
                save.step();
                std::cout << (sqlite3_changes(database_.handle()) == 1
                    ? "Added to your wishlist.\n" : "That product is already in your wishlist.\n");
            } else {
                Statement remove(database_.handle(),
                    "DELETE FROM wishlists WHERE username=? AND product_id=?");
                remove.bind(1, user.username());
                remove.bind(2, id);
                remove.step();
                std::cout << (sqlite3_changes(database_.handle()) == 1
                    ? "Removed from your wishlist.\n" : "That product was not in your wishlist.\n");
            }
        }
    }

    void rateProduct(const User& user) {
        showProducts();
        const int id = readInt("Product ID to rate: ", 1, 1000000000);
        Product product(0, "", "", 1, 0);
        if (!getProduct(id, product)) {
            std::cout << "Product not found.\n";
            return;
        }
        const int rating = readInt("Your rating (1-5): ", 1, 5);
        Statement save(database_.handle(),
            "INSERT INTO product_ratings(username,product_id,rating) VALUES(?,?,?) "
            "ON CONFLICT(username,product_id) DO UPDATE SET "
            "rating=excluded.rating,created_at=datetime('now','localtime')");
        save.bind(1, user.username());
        save.bind(2, id);
        save.bind(3, rating);
        save.step();
        std::cout << "Thanks! Your rating for " << product.name() << " has been saved.\n";
    }

    void checkout(const User& user, Cart& cart) {
        if (cart.empty()) {
            std::cout << "Your cart is empty.\n";
            return;
        }
        viewCart(cart);
        const std::string coupon = upper(readLine("Coupon (press Enter to skip): "));
        try {
            database_.execute("BEGIN IMMEDIATE");
            long long subtotal = 0;
            struct CheckoutLine { int id; std::string name; int qty; long long price; };
            std::vector<CheckoutLine> lines;

            for (const auto& entry : cart.items()) {
                Statement productQuery(database_.handle(),
                    "SELECT name,price_paise,stock FROM products WHERE id=?");
                productQuery.bind(1, entry.first);
                if (!productQuery.step()) throw std::runtime_error("A cart product no longer exists.");
                const int stock = productQuery.intColumn(2);
                if (entry.second > stock)
                    throw std::runtime_error("Insufficient stock for " + productQuery.textColumn(0) + ". Available: " + std::to_string(stock));
                const long long price = productQuery.int64Column(1);
                if (price > (std::numeric_limits<long long>::max() - subtotal) / entry.second)
                    throw std::runtime_error("Order total is too large.");
                subtotal += price * entry.second;
                lines.push_back({entry.first, productQuery.textColumn(0), entry.second, price});
            }

            long long discount = 0;
            if (coupon == "WELCOME10") discount = subtotal / 10;
            else if (coupon == "SAVE500" && subtotal >= 300000) discount = 50000;
            else if (!coupon.empty()) std::cout << "Coupon not applicable; proceeding without a discount.\n";
            discount = std::min(discount, subtotal);
            const long long shipping = subtotal >= 200000 ? 0 : 9900;
            const long long total = subtotal - discount + shipping;
            const std::string appliedCoupon = discount > 0 ? coupon : "";

            for (const CheckoutLine& line : lines) {
                Statement update(database_.handle(),
                    "UPDATE products SET stock=stock-? WHERE id=? AND stock>=?");
                update.bind(1, line.qty);
                update.bind(2, line.id);
                update.bind(3, line.qty);
                update.step();
                if (sqlite3_changes(database_.handle()) != 1)
                    throw std::runtime_error("Inventory changed during checkout. Please try again.");
            }

            Statement orderInsert(database_.handle(),
                "INSERT INTO orders(username,subtotal_paise,discount_paise,shipping_paise,total_paise,coupon) VALUES(?,?,?,?,?,?)");
            orderInsert.bind(1, user.username());
            orderInsert.bind(2, subtotal);
            orderInsert.bind(3, discount);
            orderInsert.bind(4, shipping);
            orderInsert.bind(5, total);
            orderInsert.bind(6, appliedCoupon);
            orderInsert.step();
            const long long orderId = database_.lastInsertId();

            for (const CheckoutLine& line : lines) {
                Statement itemInsert(database_.handle(),
                    "INSERT INTO order_items(order_id,product_id,product_name,quantity,unit_price_paise) VALUES(?,?,?,?,?)");
                itemInsert.bind(1, orderId);
                itemInsert.bind(2, line.id);
                itemInsert.bind(3, line.name);
                itemInsert.bind(4, line.qty);
                itemInsert.bind(5, line.price);
                itemInsert.step();
            }
            clearSavedCart(user);
            database_.execute("COMMIT");
            cart.clear();

            std::cout << "\n============= ORDER CONFIRMED =============\n"
                      << "Order ID: " << orderId << '\n'
                      << "Subtotal: " << moneyString(subtotal) << '\n'
                      << "Discount: -" << moneyString(discount) << '\n'
                      << "Shipping: " << moneyString(shipping) << '\n'
                      << "Total paid: " << moneyString(total) << '\n'
                      << "Your order has been saved to the SQLite database.\n";
        } catch (const std::exception& error) {
            try { database_.execute("ROLLBACK"); } catch (...) {}
            std::cout << "Checkout failed: " << error.what() << '\n';
        }
    }

    void orderHistory(const User& user) {
        Statement orders(database_.handle(),
            "SELECT id,created_at,subtotal_paise,discount_paise,shipping_paise,total_paise,coupon "
            "FROM orders WHERE username=? ORDER BY id DESC");
        orders.bind(1, user.username());
        std::vector<int> orderIds;
        std::cout << "\n+-------------------------- ORDER HISTORY --------------------------+\n";
        bool found = false;
        while (orders.step()) {
            found = true;
            orderIds.push_back(orders.intColumn(0));
            Order order(orders.intColumn(0), orders.textColumn(1), orders.int64Column(2),
                        orders.int64Column(3), orders.int64Column(4), orders.int64Column(5),
                        orders.textColumn(6));
            std::cout << "\nOrder #" << order.id() << " | " << order.date();
            if (!order.coupon().empty()) std::cout << " | Coupon: " << order.coupon();
            std::cout << '\n';
            Statement items(database_.handle(),
                "SELECT product_name,quantity,unit_price_paise FROM order_items WHERE order_id=?");
            items.bind(1, order.id());
            while (items.step()) {
                std::cout << "  " << items.textColumn(0) << " x " << items.intColumn(1)
                          << " @ " << moneyString(items.int64Column(2)) << '\n';
            }
            std::cout << "  Subtotal: " << moneyString(order.subtotal())
                      << " | Discount: " << moneyString(order.discount())
                      << " | Shipping: " << moneyString(order.shipping())
                      << " | Total: " << moneyString(order.total()) << '\n';
        }
        if (!found) std::cout << "You have not placed any orders yet.\n";
        else if (readInt("\nExport a receipt to a text file? (1 Yes, 0 No): ", 0, 1) == 1) {
            const int orderId = readInt("Order ID to export: ", 1, 1000000000);
            if (std::find(orderIds.begin(), orderIds.end(), orderId) == orderIds.end()) {
                std::cout << "That order does not belong to your account.\n";
                return;
            }
            exportReceipt(user, orderId);
        }
    }

    void exportReceipt(const User& user, int orderId) {
        Statement order(database_.handle(),
            "SELECT created_at,subtotal_paise,discount_paise,shipping_paise,total_paise,coupon "
            "FROM orders WHERE id=? AND username=?");
        order.bind(1, orderId);
        order.bind(2, user.username());
        if (!order.step()) {
            std::cout << "Order not found for this account.\n";
            return;
        }

        const std::filesystem::path directory("receipts");
        std::filesystem::create_directories(directory);
        const std::filesystem::path file = directory / ("receipt_" + std::to_string(orderId) + ".txt");
        std::ofstream receipt(file);
        if (!receipt) throw std::runtime_error("Could not create receipt file: " + file.string());

        receipt << "====================================================\n"
                << "                 C++ ONLINE STORE\n"
                << "                     RECEIPT\n"
                << "====================================================\n"
                << "Order: #" << orderId << "\n"
                << "Customer: " << user.username() << "\n"
                << "Date: " << order.textColumn(0) << "\n\n"
                << std::left << std::setw(28) << "Product"
                << std::right << std::setw(8) << "Qty"
                << std::setw(14) << "Unit price"
                << std::setw(14) << "Line total" << '\n'
                << std::string(64, '-') << '\n';
        Statement items(database_.handle(),
            "SELECT product_name,quantity,unit_price_paise FROM order_items WHERE order_id=?");
        items.bind(1, orderId);
        while (items.step()) {
            const long long lineTotal = items.int64Column(2) * items.intColumn(1);
            receipt << std::left << std::setw(28) << items.textColumn(0).substr(0, 26)
                    << std::right << std::setw(8) << items.intColumn(1)
                    << std::setw(14) << moneyString(items.int64Column(2))
                    << std::setw(14) << moneyString(lineTotal) << '\n';
        }
        receipt << std::string(64, '-') << '\n'
                << "Subtotal: " << moneyString(order.int64Column(1)) << '\n'
                << "Discount: -" << moneyString(order.int64Column(2)) << '\n'
                << "Shipping: " << moneyString(order.int64Column(3)) << '\n';
        if (!order.textColumn(5).empty())
            receipt << "Coupon: " << order.textColumn(5) << '\n';
        receipt << "Total paid: " << moneyString(order.int64Column(4)) << '\n'
                << "====================================================\n";
        receipt.close();
        if (!receipt) throw std::runtime_error("Could not finish writing receipt: " + file.string());
        std::cout << "Receipt saved to " << file.string() << '\n';
    }

    void customerSession(const User& user) {
        Cart cart;
        loadCart(user, cart);
        if (!cart.empty())
            std::cout << "Welcome back. Your saved cart has " << cart.items().size()
                      << " product type(s).\n";
        while (true) {
            std::cout << "\n+---------------------- STORE MENU ----------------------+\n"
                      << "  Signed in as " << user.username()
                      << " | Cart: " << cart.items().size() << " product type(s)\n"
                      << "  1. Browse products        2. Search catalogue\n"
                      << "  3. Filter by category     4. Filter by price range\n"
                      << "  5. Sort by lowest price   6. Add product to cart\n"
                      << "  7. View cart              8. Update/remove cart item\n"
                      << "  9. Checkout              10. Order history / receipts\n"
                      << " 11. Wishlist              12. Rate a product\n";
            if (user.isAdmin()) std::cout << " 13. Admin inventory panel\n";
            std::cout << "  0. Logout\n";
            const int choice = readInt("Choose an option: ", 0, user.isAdmin() ? 13 : 12);
            switch (choice) {
                case 0: return;
                case 1: showProducts(); break;
                case 2: showProducts(readLine("Search name, category, or product ID: ")); break;
                case 3:
                    showCategories();
                    showProducts("", false, readLine("Enter exact category: "));
                    break;
                case 4: {
                    const long long minimum = readWholeRupees("Minimum price (Rs.): ", 0, 100000000);
                    const long long maximum = readWholeRupees("Maximum price (Rs.): ", 0, 100000000);
                    if (minimum > maximum) std::cout << "Minimum price must not exceed maximum price.\n";
                    else showProducts("", false, "", minimum, maximum);
                    break;
                }
                case 5: showProducts("", true); break;
                case 6: addToCart(user, cart); break;
                case 7: viewCart(cart); break;
                case 8: manageCart(user, cart); break;
                case 9: checkout(user, cart); break;
                case 10: orderHistory(user); break;
                case 11: wishlistMenu(user); break;
                case 12: rateProduct(user); break;
                case 13: if (user.isAdmin()) adminPanel(); break;
                default: break;
            }
        }
    }

    void adminPanel() {
        while (true) {
            std::cout << "\n=============== ADMIN INVENTORY ===============\n"
                      << "1. Add product\n2. Restock product\n3. View inventory\n0. Back\n";
            const int choice = readInt("Choose: ", 0, 3);
            if (choice == 0) return;
            if (choice == 3) { showProducts(); continue; }
            if (choice == 1) {
                const std::string name = readLine("Product name: ");
                const std::string category = readLine("Category: ");
                if (name.empty() || category.empty()) {
                    std::cout << "Name and category cannot be empty.\n";
                    continue;
                }
                const long long price = readWholeRupees("Price in rupees: ", 1, 100000000);
                const int stock = readInt("Initial stock: ", 0, 1000000);
                Statement insert(database_.handle(),
                    "INSERT INTO products(name,category,price_paise,stock) VALUES(?,?,?,?)");
                insert.bind(1, name);
                insert.bind(2, category);
                insert.bind(3, price);
                insert.bind(4, stock);
                insert.step();
                std::cout << "Product added with ID " << database_.lastInsertId() << ".\n";
            } else if (choice == 2) {
                showProducts();
                const int id = readInt("Product ID to restock: ", 1, 1000000000);
                const int quantity = readInt("Units to add: ", 1, 1000000);
                Statement update(database_.handle(), "UPDATE products SET stock=stock+? WHERE id=?");
                update.bind(1, quantity);
                update.bind(2, id);
                update.step();
                if (sqlite3_changes(database_.handle()) == 1) std::cout << "Inventory updated.\n";
                else std::cout << "Product not found.\n";
            }
        }
    }
};

} // namespace storeapp

int main(int argc, char* argv[]) {
    try {
        storeapp::Store store("store.db");
        if (argc == 2 && std::string(argv[1]) == "--create-admin") {
            store.createAdminFromCommand();
        } else if (argc == 1) {
            store.run();
        } else {
            std::cout << "Usage: online_store [--create-admin]\n";
            return 1;
        }
    } catch (const std::exception& error) {
        std::cerr << "Fatal error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
