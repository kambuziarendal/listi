// SPDX-License-Identifier: MIT
#pragma once
#include <string>
#include <cstdint>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sqlite3.h>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace Listi::ListeningSql {
class Database {
public:
  sqlite3* db = nullptr;
  Database(const std::string& path, bool writing) {
    if (writing) {
      // SQLite chooses permissions from its environment. Create new private
      // settings with an explicit mode without changing the process umask.
      int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
      if (fd >= 0) close(fd);
      else if (errno != EEXIST) throw std::runtime_error(strerror(errno));
    }
    const int access = writing ? SQLITE_OPEN_READWRITE : SQLITE_OPEN_READONLY;
    if (sqlite3_open_v2(path.c_str(), &db, access | SQLITE_OPEN_NOFOLLOW, nullptr) != SQLITE_OK) {
      std::string error = db ? sqlite3_errmsg(db) : "Cannot open listening settings.";
      sqlite3_close(db); db = nullptr;
      throw std::runtime_error(error);
    }
    sqlite3_busy_timeout(db, 1200);
  }
  Database(const Database&) = delete;
  Database& operator=(const Database&) = delete;
  ~Database() { sqlite3_close(db); }
  void Exec(const char* sql) {
    if (sqlite3_exec(db, sql, nullptr, nullptr, nullptr) != SQLITE_OK)
      throw std::runtime_error(sqlite3_errmsg(db));
  }
};

class Statement {
public:
  sqlite3_stmt* q = nullptr;
  explicit Statement(Database& file, const char* sql) : db(file.db) {
    if (sqlite3_prepare_v2(db, sql, -1, &q, nullptr) != SQLITE_OK)
      throw std::runtime_error(sqlite3_errmsg(db));
  }
  Statement(const Statement&) = delete;
  Statement& operator=(const Statement&) = delete;
  ~Statement() { sqlite3_finalize(q); }
  void Bind(int i, const std::string& value) {
    Check(sqlite3_bind_text(q, i, value.c_str(), value.size(), SQLITE_TRANSIENT));
  }
  void Bind(int i, int64_t value) { Check(sqlite3_bind_int64(q, i, value)); }
  bool Row() {
    int rc = sqlite3_step(q);
    if (rc == SQLITE_ROW) return true;
    if (rc != SQLITE_DONE) throw std::runtime_error(sqlite3_errmsg(db));
    return false;
  }
  std::string Text(int col) const {
    const char* p = reinterpret_cast<const char*>(sqlite3_column_text(q, col));
    if (!p) throw std::runtime_error("Invalid listening settings.");
    return std::string(p, sqlite3_column_bytes(q, col));
  }
private:
  sqlite3* db;
  void Check(int result) {
    if (result != SQLITE_OK) throw std::runtime_error(sqlite3_errmsg(db));
  }
};
}
