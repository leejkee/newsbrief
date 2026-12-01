#pragma once
#include <sqlite3.h>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace brief::detail {
inline void check(sqlite3* db, int rc) {
    if (rc != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db));
}
inline void exec(sqlite3* db, const char* sql) {
    check(db, sqlite3_exec(db, sql, nullptr, nullptr, nullptr));
}
class Statement {
    sqlite3_stmt* stmt;
public:
    Statement(sqlite3* db, const char* sql) { check(db, sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr)); }
    ~Statement() { sqlite3_finalize(stmt); }
    void bind(int i, const std::string& value) {
        check(sqlite3_db_handle(stmt), sqlite3_bind_text(stmt, i, value.data(), value.size(), SQLITE_TRANSIENT));
    }
    void bind(int i, std::int64_t value) { check(sqlite3_db_handle(stmt), sqlite3_bind_int64(stmt, i, value)); }
    bool next() {
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_ROW) return true;
        if (rc != SQLITE_DONE) check(sqlite3_db_handle(stmt), rc);
        return false;
    }
    std::string str(int i) {
        auto p = sqlite3_column_text(stmt, i);
        return p ? std::string(reinterpret_cast<const char*>(p), sqlite3_column_bytes(stmt,i)) : "";
    }
    bool is_null(int i) { return sqlite3_column_type(stmt, i) == SQLITE_NULL; }
    std::int64_t num(int i) { return sqlite3_column_int64(stmt, i); }
};
class Transaction {
    sqlite3* db;
    bool committed = false;
public:
    explicit Transaction(sqlite3* conn): db(conn) { exec(db, "BEGIN IMMEDIATE"); }
    ~Transaction() { if (!committed) sqlite3_exec(db,"ROLLBACK",nullptr,nullptr,nullptr); }
    void commit() { exec(db, "COMMIT"); committed = true; }
};
}
