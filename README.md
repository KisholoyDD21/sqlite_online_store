<div align="center">

# C++ Online Store

### A terminal-based shopping and inventory management system built with C++17, SQLite, and OpenSSL.

<p>
  <img alt="C++17" src="https://img.shields.io/badge/C%2B%2B-17-00599C?style=for-the-badge&logo=cplusplus&logoColor=white">
  <img alt="CMake" src="https://img.shields.io/badge/CMake-3.16%2B-064F8C?style=for-the-badge&logo=cmake&logoColor=white">
  <img alt="SQLite" src="https://img.shields.io/badge/SQLite-3-003B57?style=for-the-badge&logo=sqlite&logoColor=white">
  <img alt="OpenSSL" src="https://img.shields.io/badge/OpenSSL-PBKDF2--SHA256-721412?style=for-the-badge&logo=openssl&logoColor=white">
  <img alt="STL" src="https://img.shields.io/badge/C%2B%2B%20Standard%20Library-STL-00599C?style=for-the-badge">
</p>
<p>
  <img alt="Platform: Windows" src="https://img.shields.io/badge/Platform-Windows-0078D6?style=flat-square&logo=windows&logoColor=white">
  <img alt="Platform: Linux" src="https://img.shields.io/badge/Platform-Linux-FCC624?style=flat-square&logo=linux&logoColor=black">
  <img alt="Application type" src="https://img.shields.io/badge/Type-Console%20Application-555555?style=flat-square">
</p>

A compact C++ project demonstrating object-oriented programming, persistent relational data, account authentication, inventory control, and transactional checkout.

</div>

---

## Overview

**C++ Online Store** is a menu-driven shopping application for the terminal. Customers can create accounts, browse and search a product catalogue, manage a cart, apply discount coupons, complete a simulated checkout, and review their order history. An administrator can add products and restock inventory.

Unlike an in-memory demonstration, the application stores its data in a local **SQLite database**. Accounts, products, inventory changes, and completed orders remain available after the program closes.

> **Project scope:** This is an educational, local console application. It is not a hosted e-commerce website and does not connect to a payment gateway, courier service, or remote server.

## Features

### Customer experience

- Browse the product catalogue before creating an account or logging in.
- Account registration and login with persistent user records.
- Product catalogue with multi-word name/category/ID search, category filtering, price-range filtering, and ascending price sorting.
- Low-stock and out-of-stock labels, plus average customer ratings.
- Shopping cart with quantity updates, item removal, and automatic saving between sessions.
- A persistent wishlist for products to revisit later.
- Customer product ratings (1-5); each customer can update their rating.
- Checkout with stock validation and a detailed order summary.
- Personal order history, including purchased item and price snapshots, with text receipt export.

### Store and inventory management

- Administrator account creation through a dedicated command-line option.
- Admin inventory panel to add products, restock existing products, and view inventory.
- Sample products are inserted automatically when the product table is empty.
- Stock is revalidated and deducted during checkout.

### Pricing rules

| Rule | Behaviour |
|---|---|
| `WELCOME10` | Applies a 10% discount to the subtotal. |
| `SAVE500` | Applies a ₹500 discount when the subtotal is at least ₹3,000. |
| Shipping | Free for subtotals of ₹2,000 or more; otherwise ₹99. |
| Currency storage | Amounts are stored as integer paise to avoid floating-point rounding. |

A coupon is recorded on the order only when it produces a discount. Discounts are capped at the order subtotal.

## Technology stack

| Technology | Role in the project |
|---|---|
| **C++17** | Application language and object-oriented implementation. |
| **C++ Standard Library (STL)** | `vector`, `map`, strings, algorithms, streams, smart pointers, and utilities. |
| **SQLite 3** | Embedded relational database for users, products, orders, and order items. |
| **OpenSSL Crypto** | Secure random salt generation and PBKDF2-HMAC-SHA-256 password hashing. |
| **CMake 3.16+** | Cross-platform project configuration and build generation. |

## Architecture

The current implementation is intentionally compact: the application classes and database utilities are kept in `src/main.cpp`. The diagram below shows the logical responsibilities within the program; it does not imply that each class is in a separate source file.

```mermaid
flowchart TD
    A[Console Interface] --> B[Store Controller]
    B --> C[User / Product / Cart / Order Models]
    B --> D[PasswordHasher]
    B --> E[Database Wrapper]
    E --> F[Statement Wrapper]
    F --> G[(SQLite Database)]
    D --> H[OpenSSL Crypto]
    G --> T[Persistent Store Data]
    T --> U[Users]
    T --> P[Products and Inventory]
    T --> O[Orders]
    T --> I[Order Items]
```

### Main components

| Component | Responsibility |
|---|---|
| `Store` | Coordinates registration, login, customer sessions, cart operations, checkout, order history, and admin actions. |
| `User` | Represents the authenticated username and role. |
| `Product` | Represents a catalogue item, category, price, and available stock. |
| `Cart` | Holds product IDs and requested quantities for the current session. |
| `Order` / `OrderItem` | Represent order totals and purchased item details. |
| `Database` | Owns the SQLite connection, configures the database, and creates the schema. |
| `Statement` | Wraps prepared SQLite statements and parameter binding. |
| `PasswordHasher` | Generates salts and derives/verifies password hashes using OpenSSL. |

### Database model

```mermaid
erDiagram
    USERS ||--o{ ORDERS : places
    ORDERS ||--|{ ORDER_ITEMS : contains
    PRODUCTS o|--o{ ORDER_ITEMS : references

    USERS {
        text username PK
        text salt
        text password_hash
        text role
        text created_at
    }
    PRODUCTS {
        integer id PK
        text name
        text category
        integer price_paise
        integer stock
    }
    ORDERS {
        integer id PK
        text username FK
        text created_at
        integer subtotal_paise
        integer discount_paise
        integer shipping_paise
        integer total_paise
        text coupon
    }
    ORDER_ITEMS {
        integer id PK
        integer order_id FK
        integer product_id FK
        text product_name
        integer quantity
        integer unit_price_paise
    }
```

`order_items` stores the product name and unit price at the time of purchase. This preserves the receipt details if a product is later renamed or removed. If a referenced product is deleted, its `product_id` becomes `NULL`; the order snapshot remains.

## How it works

### 1. Account registration and login

1. A customer chooses a username and password.
2. The application validates the username and password length.
3. OpenSSL generates a random 16-byte salt.
4. PBKDF2-HMAC-SHA-256 derives a 32-byte password hash using 250,000 iterations.
5. The salt and derived hash are saved in SQLite. The original password is not stored.
6. During login, the entered password is derived again and compared with the stored hash using `CRYPTO_memcmp`.

### 2. Shopping and cart management

Product information is read from SQLite. Search and category filters use parameterized SQL queries, while the cart keeps product IDs and quantities in a `std::map` during the active customer session. The cart is session-only; completed orders are persistent.

### 3. Checkout transaction

Checkout is performed inside a SQLite write transaction. This keeps stock deductions and order records consistent if an operation fails.

```mermaid
flowchart TD
    A[Customer checks out] --> B[Begin SQLite transaction]
    B --> C[Reload products and validate stock]
    C --> D{All items available?}
    D -- No --> R[Rollback transaction]
    D -- Yes --> E[Calculate subtotal, discount and shipping]
    E --> F[Deduct inventory]
    F --> G[Insert order]
    G --> H[Insert order item snapshots]
    H --> I{All database operations succeed?}
    I -- No --> R
    I -- Yes --> J[Commit transaction]
    J --> K[Clear cart and show receipt]
```

The transaction uses `BEGIN IMMEDIATE`, commits only after inventory and order records have been written, and rolls back on failure.

## Project structure

```text
sqlite_online_store/
├── .github/
│   └── workflows/
│       └── build.yml       # Ubuntu and Windows build checks
├── .gitignore
├── CMakeLists.txt
├── README.md
└── src/
    └── main.cpp            # Models, database layer, authentication and app flow
```

The SQLite database (`store.db`) is created in the application's **current working directory** the first time the program runs. It is intentionally excluded from version control.

## Viewing products and shopping

1. Run the application from the project directory.
2. Choose **Browse products** at the welcome menu to view available items without an account. Products marked `LOW` have fewer than five units; `OUT` means no stock. Ratings show the average and number of ratings, or `New` if unrated.
3. To add items to a cart, create an account or log in, then choose **Add product to cart**. The cart is saved to your account when you make changes and restored the next time you log in.
4. Use **Search catalogue** for one or more words or a product ID, or filter by category or price range.
5. In **Order history / receipts**, choose to export a receipt. Text receipts are written to the `receipts` folder under the application's current working directory.

## Getting started

### Requirements

- C++17 compiler: GCC 9+, Clang 10+, or a recent MSVC-compatible toolchain.
- CMake 3.16 or newer.
- SQLite 3 development library.
- OpenSSL 1.1.1 or newer (OpenSSL 3 is also supported by the used APIs).
- Git (optional, for cloning the repository).

### Windows 10/11 — VS Code + MSYS2 UCRT64

This is the recommended setup for building with GCC from VS Code on Windows.

1. Install [Visual Studio Code](https://code.visualstudio.com/) and [MSYS2](https://www.msys2.org/).
2. Open the **MSYS2 UCRT64** terminal and update the package database:

   ```bash
   pacman -Syu
   ```

   Follow any prompt to close/reopen the terminal, then run the update command again if requested.

3. Install the compiler, CMake, Ninja, SQLite, and OpenSSL packages:

   ```bash
   pacman -S --needed \
     mingw-w64-ucrt-x86_64-gcc \
     mingw-w64-ucrt-x86_64-cmake \
     mingw-w64-ucrt-x86_64-ninja \
     mingw-w64-ucrt-x86_64-sqlite3 \
     mingw-w64-ucrt-x86_64-openssl
   ```

4. Add `C:\msys64\ucrt64\bin` to the Windows `PATH`, then restart VS Code so its terminal can find the tools.
5. Clone the repository and open its folder in VS Code:

   ```powershell
   git clone https://github.com/<YOUR-USERNAME>/<YOUR-REPOSITORY>.git
   cd <YOUR-REPOSITORY>
   code .
   ```

6. In the VS Code terminal (PowerShell is fine after the PATH is configured), configure and build:

   ```powershell
   cmake -S . -B build -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++
   cmake --build build
   ```

7. Run the application from the repository root:

   ```powershell
   .\build\online_store.exe
   ```

**Tip:** If you already use Visual Studio's MSVC compiler, install the SQLite and OpenSSL development dependencies through a package manager such as [vcpkg](https://github.com/microsoft/vcpkg), then configure CMake with the vcpkg toolchain file. Do not mix libraries from different toolchains (for example, MSVC libraries with the MSYS2 UCRT64 GCC toolchain).

### Ubuntu / Debian / Kali Linux

Install the required packages:

```bash
sudo apt update
sudo apt install build-essential cmake libsqlite3-dev libssl-dev
```

Configure, build, and run:

```bash
cmake -S . -B build
cmake --build build -j
./build/online_store
```

### Create an administrator account

Run this once on a new database to create the first administrator. The password must contain at least 10 characters.

**Windows (PowerShell):**

```powershell
.\build\online_store.exe --create-admin
```

**Linux:**

```bash
./build/online_store --create-admin
```

The setup command refuses to create another administrator if one already exists in the database. Log in with that account and select **Admin inventory panel** to add products or restock inventory.

## Data persistence and backups

The program creates `store.db` automatically. It contains:

- `users` — usernames, password salts, password hashes, and roles.
- `products` — catalogue entries, prices, categories, and stock.
- `orders` — customer, timestamp, subtotal, discount, shipping, total, and coupon.
- `order_items` — purchased product snapshots, quantities, and unit prices.

Keep `store.db` to retain application data. For a simple backup, close the application and copy the database file to a safe location. The database uses SQLite WAL journaling; if backing up while the application is running, use SQLite's backup API or a WAL-aware backup procedure rather than copying only the main database file.

## Security considerations and limitations

- Passwords are salted and derived with PBKDF2-HMAC-SHA-256 (250,000 iterations) through OpenSSL; salts are generated with OpenSSL's cryptographically secure random generator.
- Password input is currently read using ordinary terminal line input, so typed characters are visible. Hidden terminal input has not been implemented.
- This is a local learning project. It does not implement network transport, session tokens, login rate limiting, password reset, email verification, audit logging, or payment processing.
- The SQLite database is not encrypted. Protect the database file and the machine account that can access it.
- For a production-facing service, use a reviewed authentication/session architecture, consider Argon2id, add operational controls, and obtain a security review before handling real customer data.

## Build checks

A GitHub Actions workflow builds the project on **Ubuntu** and **Windows** when code is pushed or a pull request is opened. The workflow checks compilation; it does not represent an end-to-end test suite or certify production readiness.

## Learning outcomes

This project is useful for practising:

- Classes, encapsulation, object lifetimes, RAII, and smart pointers.
- STL containers and algorithms (`std::vector`, `std::map`, `std::transform`, `std::sort`, and `std::find_if`).
- File/database persistence concepts and relational data modelling.
- SQLite prepared statements, parameter binding, indexes, constraints, foreign keys, and transactions.
- Password salting, key derivation, and constant-time comparison concepts.
- CMake-based builds across development environments.

## Contributing

Suggestions, bug reports, and pull requests are welcome. For a significant change, open an issue first to discuss the proposed implementation. Keep changes focused and include build or test instructions where relevant.

## License

No license has been added to this repository yet. Unless a license is added, standard copyright restrictions apply and others should not assume they have permission to reuse, modify, or distribute the code.

---

<div align="center">

**Built as a C++ learning project focused on practical OOP, STL, databases, and application design.**

</div>
