#include "httplib.h"
#include <nlohmann/json.hpp>
#include <sqlite3.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/sha.h>

#include <cstdlib>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>
#include <ctime>
#include <regex>

using json = nlohmann::json;

static std::string dbPath() {
    const char* p = std::getenv("DB_PATH");
    return p ? p : "database/studentspend.db";
}

static void execSql(sqlite3* db, const char* sql) {
    char* err = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &err) != SQLITE_OK) {
        std::string message = err ? err : "SQLite error";
        sqlite3_free(err);
        throw std::runtime_error(message);
    }
}

static sqlite3* openDb() {
    sqlite3* db = nullptr;
    if (sqlite3_open(dbPath().c_str(), &db) != SQLITE_OK) {
        std::string e = db ? sqlite3_errmsg(db) : "Cannot open database";
        if (db) sqlite3_close(db);
        throw std::runtime_error(e);
    }
    sqlite3_busy_timeout(db, 5000);
    return db;
}

static void initDb() {
    sqlite3* db = openDb();
    try {
        execSql(db, "PRAGMA foreign_keys = ON;");
        execSql(db, R"SQL(
            CREATE TABLE IF NOT EXISTS users (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                username TEXT NOT NULL,
                email TEXT NOT NULL UNIQUE COLLATE NOCASE,
                password_salt TEXT NOT NULL,
                password_hash TEXT NOT NULL,
                budget REAL NOT NULL DEFAULT 0,
                created_at TEXT NOT NULL DEFAULT (datetime('now'))
            );
            CREATE TABLE IF NOT EXISTS expenses (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                user_id INTEGER NOT NULL,
                description TEXT NOT NULL,
                category TEXT NOT NULL,
                amount REAL NOT NULL CHECK(amount > 0),
                created_at TEXT NOT NULL DEFAULT (datetime('now')),
                FOREIGN KEY(user_id) REFERENCES users(id) ON DELETE CASCADE
            );
            CREATE INDEX IF NOT EXISTS idx_expenses_user ON expenses(user_id, id DESC);
            CREATE TABLE IF NOT EXISTS sessions (
                token_hash TEXT PRIMARY KEY,
                user_id INTEGER NOT NULL,
                expires_at INTEGER NOT NULL,
                FOREIGN KEY(user_id) REFERENCES users(id) ON DELETE CASCADE
            );
        )SQL");
    } catch (...) {
        sqlite3_close(db);
        throw;
    }
    sqlite3_close(db);
}

static std::string hex(const unsigned char* data, size_t len) {
    std::ostringstream out;
    out << std::hex << std::setfill('0');
    for (size_t i = 0; i < len; ++i) out << std::setw(2) << (int)data[i];
    return out.str();
}

static std::string randomHex(size_t bytes) {
    std::vector<unsigned char> buf(bytes);
    if (RAND_bytes(buf.data(), (int)buf.size()) != 1) throw std::runtime_error("Secure random generation failed");
    return hex(buf.data(), buf.size());
}

static std::string sha256(const std::string& value) {
    unsigned char hash[SHA256_DIGEST_LENGTH];
    SHA256(reinterpret_cast<const unsigned char*>(value.data()), value.size(), hash);
    return hex(hash, sizeof(hash));
}

static std::string passwordHash(const std::string& password, const std::string& salt) {
    unsigned char hash[32];
    if (PKCS5_PBKDF2_HMAC(password.c_str(), (int)password.size(),
        reinterpret_cast<const unsigned char*>(salt.data()), (int)salt.size(),
        210000, EVP_sha256(), sizeof(hash), hash) != 1) {
        throw std::runtime_error("Password hashing failed");
    }
    return hex(hash, sizeof(hash));
}

static json bodyJson(const httplib::Request& req) {
    try { return json::parse(req.body); }
    catch (...) { return json::object(); }
}

static void sendJson(httplib::Response& res, const json& value, int status = 200) {
    res.status = status;
    res.set_content(value.dump(), "application/json; charset=utf-8");
}

static void error(httplib::Response& res, const std::string& message, int status = 400) {
    sendJson(res, {{"error", message}}, status);
}

static std::string cookieValue(const httplib::Request& req, const std::string& name) {
    std::string cookies = req.get_header_value("Cookie");
    std::regex pattern("(?:^|;\\s*)" + name + "=([^;]*)");
    std::smatch match;
    if (std::regex_search(cookies, match, pattern)) return match[1].str();
    return "";
}

static int authenticatedUser(const httplib::Request& req) {
    std::string token = cookieValue(req, "studentspend_session");
    if (token.empty()) return 0;
    sqlite3* db = openDb();
    sqlite3_stmt* stmt = nullptr;
    int userId = 0;
    const char* sql = "SELECT user_id FROM sessions WHERE token_hash=? AND expires_at>?";
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        std::string tokenHash = sha256(token);
        sqlite3_bind_text(stmt, 1, tokenHash.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(stmt, 2, (sqlite3_int64)std::time(nullptr));
        if (sqlite3_step(stmt) == SQLITE_ROW) userId = sqlite3_column_int(stmt, 0);
    }
    if (stmt) sqlite3_finalize(stmt);
    sqlite3_close(db);
    return userId;
}

static void setSessionCookie(httplib::Response& res, const std::string& token) {
    const char* render = std::getenv("RENDER");
    bool secure = render && std::string(render) == "true";
    std::string cookie = "studentspend_session=" + token +
        "; Path=/; HttpOnly; SameSite=Lax; Max-Age=604800";
    if (secure) cookie += "; Secure";
    res.set_header("Set-Cookie", cookie);
}

static void clearSessionCookie(httplib::Response& res) {
    const char* render = std::getenv("RENDER");
    bool secure = render && std::string(render) == "true";
    std::string cookie = "studentspend_session=; Path=/; HttpOnly; SameSite=Lax; Max-Age=0";
    if (secure) cookie += "; Secure";
    res.set_header("Set-Cookie", cookie);
}

static std::string createSession(int userId) {
    std::string token = randomHex(32);
    sqlite3* db = openDb();
    sqlite3_stmt* stmt = nullptr;
    const char* sql = "INSERT INTO sessions(token_hash,user_id,expires_at) VALUES(?,?,?)";
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
        std::string hash = sha256(token);
        sqlite3_bind_text(stmt, 1, hash.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 2, userId);
        sqlite3_bind_int64(stmt, 3, (sqlite3_int64)std::time(nullptr) + 7 * 24 * 60 * 60);
        sqlite3_step(stmt);
    }
    if (stmt) sqlite3_finalize(stmt);
    sqlite3_close(db);
    return token;
}

static std::string textColumn(sqlite3_stmt* stmt, int col) {
    const unsigned char* value = sqlite3_column_text(stmt, col);
    return value ? reinterpret_cast<const char*>(value) : "";
}

static json userInfo(int userId) {
    sqlite3* db = openDb();
    sqlite3_stmt* stmt = nullptr;
    json result = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT id,username,email,budget FROM users WHERE id=?", -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, userId);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            result = {{"id", sqlite3_column_int(stmt, 0)},
                      {"username", textColumn(stmt, 1)},
                      {"email", textColumn(stmt, 2)},
                      {"budget", sqlite3_column_double(stmt, 3)}};
        }
    }
    if (stmt) sqlite3_finalize(stmt);
    sqlite3_close(db);
    return result;
}

static bool validCategory(const std::string& c) {
    return c == "Food" || c == "Travel" || c == "Shopping" ||
           c == "Education" || c == "Other";
}

static json dashboardData(int userId) {
    sqlite3* db = openDb();
    sqlite3_stmt* stmt = nullptr;
    double budget = 0, total = 0;
    int count = 0;
    if (sqlite3_prepare_v2(db, "SELECT budget FROM users WHERE id=?", -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, userId);
        if (sqlite3_step(stmt) == SQLITE_ROW) budget = sqlite3_column_double(stmt, 0);
    }
    if (stmt) sqlite3_finalize(stmt);
    stmt = nullptr;
    if (sqlite3_prepare_v2(db, "SELECT COALESCE(SUM(amount),0),COUNT(*) FROM expenses WHERE user_id=? AND strftime('%Y-%m',created_at)=strftime('%Y-%m','now')", -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, userId);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            total = sqlite3_column_double(stmt, 0);
            count = sqlite3_column_int(stmt, 1);
        }
    }
    if (stmt) sqlite3_finalize(stmt);
    stmt = nullptr;

    json categories = json::array();
    if (sqlite3_prepare_v2(db, "SELECT category,SUM(amount) FROM expenses WHERE user_id=? AND strftime('%Y-%m',created_at)=strftime('%Y-%m','now') GROUP BY category", -1, &stmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, userId);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            categories.push_back({{"category", textColumn(stmt, 0)}, {"amount", sqlite3_column_double(stmt, 1)}});
        }
    }
    if (stmt) sqlite3_finalize(stmt);
    sqlite3_close(db);

    double remaining = budget - total;
    std::string status = "On track";
    if (budget <= 0) status = "Set a budget";
    else if (total >= budget) status = "Budget exceeded";
    else if (total >= budget * 0.8) status = "80% budget used";

    return {{"budget", budget}, {"total", total}, {"remaining", remaining},
            {"count", count}, {"categories", categories}, {"status", status},
            {"percentage", budget > 0 ? (total / budget) * 100.0 : 0.0}};
}

int main() {
    try {
        initDb();
        httplib::Server server;

        server.Get("/api/health", [](const httplib::Request&, httplib::Response& res) {
            sendJson(res, {{"status", "ok"}, {"app", "StudentSpend"}});
        });

        server.Post("/api/register", [](const httplib::Request& req, httplib::Response& res) {
            json data = bodyJson(req);
            std::string username = data.value("username", "");
            std::string email = data.value("email", "");
            std::string password = data.value("password", "");
            if (username.size() < 2 || username.size() > 40) return error(res, "Name must be 2–40 characters.");
            if (email.size() < 5 || email.find('@') == std::string::npos) return error(res, "Enter a valid email address.");
            if (password.size() < 8) return error(res, "Password must be at least 8 characters.");
            std::string salt = randomHex(16);
            std::string hash = passwordHash(password, salt);
            sqlite3* db = openDb();
            sqlite3_stmt* stmt = nullptr;
            const char* sql = "INSERT INTO users(username,email,password_salt,password_hash) VALUES(?,?,?,?)";
            int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr);
            if (rc == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, username.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 2, email.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 3, salt.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 4, hash.c_str(), -1, SQLITE_TRANSIENT);
                rc = sqlite3_step(stmt);
            }
            int id = (int)sqlite3_last_insert_rowid(db);
            if (stmt) sqlite3_finalize(stmt);
            sqlite3_close(db);
            if (rc != SQLITE_DONE) return error(res, "That email is already registered.", 409);
            std::string token = createSession(id);
            setSessionCookie(res, token);
            sendJson(res, {{"user", userInfo(id)}}, 201);
        });

        server.Post("/api/login", [](const httplib::Request& req, httplib::Response& res) {
            json data = bodyJson(req);
            std::string email = data.value("email", "");
            std::string password = data.value("password", "");
            sqlite3* db = openDb();
            sqlite3_stmt* stmt = nullptr;
            int id = 0;
            std::string salt, stored;
            if (sqlite3_prepare_v2(db, "SELECT id,password_salt,password_hash FROM users WHERE email=? COLLATE NOCASE", -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(stmt, 1, email.c_str(), -1, SQLITE_TRANSIENT);
                if (sqlite3_step(stmt) == SQLITE_ROW) {
                    id = sqlite3_column_int(stmt, 0);
                    salt = textColumn(stmt, 1);
                    stored = textColumn(stmt, 2);
                }
            }
            if (stmt) sqlite3_finalize(stmt);
            sqlite3_close(db);
            if (!id || passwordHash(password, salt) != stored) return error(res, "Email or password is incorrect.", 401);
            setSessionCookie(res, createSession(id));
            sendJson(res, {{"user", userInfo(id)}});
        });

        server.Post("/api/logout", [](const httplib::Request& req, httplib::Response& res) {
            std::string token = cookieValue(req, "studentspend_session");
            if (!token.empty()) {
                sqlite3* db = openDb();
                sqlite3_stmt* stmt = nullptr;
                if (sqlite3_prepare_v2(db, "DELETE FROM sessions WHERE token_hash=?", -1, &stmt, nullptr) == SQLITE_OK) {
                    std::string hash = sha256(token);
                    sqlite3_bind_text(stmt, 1, hash.c_str(), -1, SQLITE_TRANSIENT);
                    sqlite3_step(stmt);
                }
                if (stmt) sqlite3_finalize(stmt);
                sqlite3_close(db);
            }
            clearSessionCookie(res);
            sendJson(res, {{"ok", true}});
        });

        server.Get("/api/me", [](const httplib::Request& req, httplib::Response& res) {
            int uid = authenticatedUser(req);
            if (!uid) return error(res, "Please sign in.", 401);
            sendJson(res, {{"user", userInfo(uid)}});
        });

        server.Get("/api/dashboard", [](const httplib::Request& req, httplib::Response& res) {
            int uid = authenticatedUser(req);
            if (!uid) return error(res, "Please sign in.", 401);
            sendJson(res, dashboardData(uid));
        });

        server.Get("/api/expenses", [](const httplib::Request& req, httplib::Response& res) {
            int uid = authenticatedUser(req);
            if (!uid) return error(res, "Please sign in.", 401);
            sqlite3* db = openDb();
            sqlite3_stmt* stmt = nullptr;
            json items = json::array();
            const char* sql = "SELECT id,description,category,amount,created_at FROM expenses WHERE user_id=? ORDER BY id DESC";
            if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_int(stmt, 1, uid);
                while (sqlite3_step(stmt) == SQLITE_ROW) {
                    items.push_back({{"id", sqlite3_column_int(stmt, 0)},
                        {"description", textColumn(stmt, 1)}, {"category", textColumn(stmt, 2)},
                        {"amount", sqlite3_column_double(stmt, 3)}, {"created_at", textColumn(stmt, 4)}});
                }
            }
            if (stmt) sqlite3_finalize(stmt);
            sqlite3_close(db);
            sendJson(res, {{"expenses", items}});
        });

        server.Post("/api/expenses", [](const httplib::Request& req, httplib::Response& res) {
            int uid = authenticatedUser(req);
            if (!uid) return error(res, "Please sign in.", 401);
            json data = bodyJson(req);
            std::string description = data.value("description", "");
            std::string category = data.value("category", "");
            double amount = data.value("amount", 0.0);
            if (description.empty() || description.size() > 120) return error(res, "Description must be 1–120 characters.");
            if (!validCategory(category)) return error(res, "Choose a valid category.");
            if (!(amount > 0 && amount <= 100000000)) return error(res, "Enter an amount greater than zero.");
            sqlite3* db = openDb();
            sqlite3_stmt* stmt = nullptr;
            int rc = sqlite3_prepare_v2(db, "INSERT INTO expenses(user_id,description,category,amount) VALUES(?,?,?,?)", -1, &stmt, nullptr);
            if (rc == SQLITE_OK) {
                sqlite3_bind_int(stmt, 1, uid);
                sqlite3_bind_text(stmt, 2, description.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 3, category.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_double(stmt, 4, amount);
                rc = sqlite3_step(stmt);
            }
            int id = (int)sqlite3_last_insert_rowid(db);
            if (stmt) sqlite3_finalize(stmt);
            sqlite3_close(db);
            if (rc != SQLITE_DONE) return error(res, "Could not save this expense.", 500);
            sendJson(res, {{"ok", true}, {"id", id}}, 201);
        });

        server.Delete(R"(/api/expenses/(\d+))", [](const httplib::Request& req, httplib::Response& res) {
            int uid = authenticatedUser(req);
            if (!uid) return error(res, "Please sign in.", 401);
            int id = std::stoi(req.matches[1]);
            sqlite3* db = openDb();
            sqlite3_stmt* stmt = nullptr;
            int changes = 0;
            if (sqlite3_prepare_v2(db, "DELETE FROM expenses WHERE id=? AND user_id=?", -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_int(stmt, 1, id);
                sqlite3_bind_int(stmt, 2, uid);
                sqlite3_step(stmt);
                changes = sqlite3_changes(db);
            }
            if (stmt) sqlite3_finalize(stmt);
            sqlite3_close(db);
            if (!changes) return error(res, "Expense not found.", 404);
            sendJson(res, {{"ok", true}});
        });

        server.Put("/api/budget", [](const httplib::Request& req, httplib::Response& res) {
            int uid = authenticatedUser(req);
            if (!uid) return error(res, "Please sign in.", 401);
            json data = bodyJson(req);
            double budget = data.value("budget", 0.0);
            if (!(budget > 0 && budget <= 1000000000)) return error(res, "Enter a valid monthly budget.");
            sqlite3* db = openDb();
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(db, "UPDATE users SET budget=? WHERE id=?", -1, &stmt, nullptr) == SQLITE_OK) {
                sqlite3_bind_double(stmt, 1, budget);
                sqlite3_bind_int(stmt, 2, uid);
                sqlite3_step(stmt);
            }
            if (stmt) sqlite3_finalize(stmt);
            sqlite3_close(db);
            sendJson(res, {{"ok", true}});
        });

        server.set_mount_point("/", "./frontend");
        const char* portEnv = std::getenv("PORT");
        int port = portEnv ? std::stoi(portEnv) : 8080;
        std::cout << "StudentSpend running on port " << port << std::endl;
        if (!server.listen("0.0.0.0", port)) {
            std::cerr << "Could not start server." << std::endl;
            return 1;
        }
    } catch (const std::exception& e) {
        std::cerr << "Startup error: " << e.what() << std::endl;
        return 1;
    }
    return 0;
}
