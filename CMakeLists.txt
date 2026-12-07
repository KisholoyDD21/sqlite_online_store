cmake_minimum_required(VERSION 3.16)
project(CppSQLiteOnlineStore LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(SQLite3 REQUIRED)
find_package(OpenSSL REQUIRED)

add_executable(online_store src/main.cpp)
target_link_libraries(online_store PRIVATE SQLite::SQLite3 OpenSSL::Crypto)

if (MSVC)
    target_compile_options(online_store PRIVATE /W4)
else()
    target_compile_options(online_store PRIVATE -Wall -Wextra -Wpedantic)
endif()
