// SPDX-License-Identifier: MIT
#include "SpokenLibrary.h"
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sqlite3.h>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace Listi {
namespace {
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
ListeningMarks LoadListeningMarks(const std::string& file) {
  ListeningMarks result;
  struct stat st{};
  if (lstat(file.c_str(), &st)) {
    if (errno == ENOENT) return result;
    throw std::runtime_error(strerror(errno));
  }
  if (!S_ISREG(st.st_mode)) throw std::runtime_error("Listening settings are not a regular file.");
  Database db(file, false);
  Statement present(db, "SELECT 1 FROM sqlite_master WHERE type='table' AND name='progress'");
  if (!present.Row()) return result; // A first transaction may not have committed yet.
  Statement rows(db, "SELECT id,path,stamp,ms,state,revision FROM progress");
  while (rows.Row()) {
    const auto state = sqlite3_column_int(rows.q, 4);
    ListeningMark mark{rows.Text(1),rows.Text(2),sqlite3_column_int64(rows.q,3),
                       ListeningStatus(state),sqlite3_column_int64(rows.q,5)};
    if (mark.ms < 0 || state < 0 || state > 2 || mark.revision < 1)
      throw std::runtime_error("Invalid listening settings.");
    result.emplace(rows.Text(0),std::move(mark));
  }
  return result;
}

void SaveListeningMark(const std::string& file, const std::string& key, ListeningMark& mark) {
  Database db(file, true);
  db.Exec("BEGIN IMMEDIATE");
  // A failed operation rolls back on close. Both the latest-book ordering
  // and the compare-and-set on this book/episode are in the same transaction.
  db.Exec("CREATE TABLE IF NOT EXISTS progress(id TEXT PRIMARY KEY NOT NULL,"
          "path TEXT NOT NULL,stamp TEXT NOT NULL,ms INTEGER NOT NULL CHECK(ms>=0),"
          "state INTEGER NOT NULL CHECK(state BETWEEN 0 AND 2),"
          "revision INTEGER UNIQUE NOT NULL)");
  Statement current(db, "SELECT revision FROM progress WHERE id=?");
  current.Bind(1,key);
  int64_t revision = current.Row() ? sqlite3_column_int64(current.q,0) : 0;
  if (revision != mark.revision)
    throw std::runtime_error("Progress changed in another window. Reopen the view before saving.");
  Statement next(db, "SELECT COALESCE(MAX(revision),0)+1 FROM progress");
  if (!next.Row()) throw std::runtime_error("Cannot allocate a listening revision.");
  revision = sqlite3_column_int64(next.q,0);
  Statement update(db, "INSERT OR REPLACE INTO progress(id,path,stamp,ms,state,revision) VALUES(?,?,?,?,?,?)");
  update.Bind(1,key); update.Bind(2,mark.path); update.Bind(3,mark.stamp);
  update.Bind(4,mark.ms); update.Bind(5,static_cast<int64_t>(mark.status)); update.Bind(6,revision);
  update.Row();
  db.Exec("COMMIT");
  mark.revision = revision;
}
}
