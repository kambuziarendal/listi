// SPDX-License-Identifier: MIT
#include "MediaArchive.h"
#include "ListeningSql.h"
#include "Sha256.h"

namespace Listi {
namespace {
using namespace ListeningSql;
constexpr size_t maxRows = 5000, maxBytes = 4*1024*1024;
void Require(bool valid) {
  if (!valid) throw std::runtime_error("Invalid or oversized media library.");
}
int Kind(MediaFolderKind kind) {
  switch (kind) {
    case MediaFolderKind::Music: return 1;
    case MediaFolderKind::Video: return 2;
    case MediaFolderKind::Podcast: return 3;
    case MediaFolderKind::Audiobook: return 4;
    default: throw std::runtime_error("Unknown library type.");
  }
}
void Field(const std::string& text, size_t& total) {
  Require(text.size()<=4096 && text.find('\0')==std::string::npos);
  total += text.size();
  Require(total<=maxBytes);
}
void Validate(const MediaIndex::Item& item, size_t& total) {
  Field(item.title,total); Field(item.artist,total); Field(item.album,total);
  Require(item.number>=0 && item.disc>=0 && item.durationMs>=0);
}
void Folder(const std::string& label,size_t& total) {
  Require(!label.empty() && label.find('/')==std::string::npos);
  Field(label,total);
}
void CheckStore(const std::string& file, bool& exists) {
  struct stat st{};
  exists = !lstat(file.c_str(),&st);
  if (!exists && errno!=ENOENT) throw std::runtime_error(strerror(errno));
  if (exists) Require(S_ISREG(st.st_mode) && st.st_uid==geteuid() &&
                      st.st_nlink==1 && !(st.st_mode&0077));
}
}
void SaveMediaSnapshot(const std::string& file,const std::string& sourceKey,const MediaSnapshot& s) {
  const auto mode=Kind(s.kind);
  Require(!sourceKey.empty() && !s.items.empty() && s.items.size()<=maxRows);
  size_t bytes=0;
  Folder(s.folder,bytes);
  Sha256 hash;
  auto append=[&](const std::string& text) {
    const auto length=std::to_string(text.size())+":";
    hash.Update(length.data(),length.size());
    hash.Update(text.data(),text.size());
  };
  append(sourceKey); append(s.folder);
  for (const auto& item:s.items) {
    Validate(item,bytes);
    append(item.title); append(item.artist); append(item.album);
    append(std::to_string(item.disc)); append(std::to_string(item.number));
    append(std::to_string(item.durationMs));
  }
  bool exists;
  CheckStore(file,exists);
  Database db(file,true);
  db.Exec("BEGIN IMMEDIATE");
  db.Exec("CREATE TABLE IF NOT EXISTS lists_v1(id INTEGER PRIMARY KEY,mode INTEGER NOT NULL,"
          "digest TEXT NOT NULL,label TEXT NOT NULL,n INTEGER NOT NULL,bytes INTEGER NOT NULL,UNIQUE(mode,digest));"
          "CREATE TABLE IF NOT EXISTS rows_v1(list INTEGER NOT NULL,pos INTEGER NOT NULL,"
          "artist TEXT NOT NULL,album TEXT NOT NULL,title TEXT NOT NULL,disc INTEGER NOT NULL,"
          "track INTEGER NOT NULL,ms INTEGER NOT NULL,PRIMARY KEY(list,pos))");
  Statement add(db,"INSERT INTO lists_v1(mode,digest,label,n,bytes) VALUES(?,?,?,?,?) ON CONFLICT(mode,digest) DO NOTHING");
  add.Bind(1,mode); add.Bind(2,hash.Finish()); add.Bind(3,s.folder);
  add.Bind(4,s.items.size()); add.Bind(5,bytes); add.Row();
  if (sqlite3_changes(db.db)) {
    const auto id=sqlite3_last_insert_rowid(db.db);
    Statement limit(db,"SELECT sum(n),sum(bytes) FROM lists_v1 WHERE mode=?");
    limit.Bind(1,mode);
    Require(limit.Row() && sqlite3_column_int64(limit.q,0)<=int64_t(maxRows)
            && sqlite3_column_int64(limit.q,1)<=int64_t(maxBytes));
    Statement row(db,"INSERT INTO rows_v1 VALUES(?,?,?,?,?,?,?,?)");
    int pos=0;
    for (const auto& item:s.items) {
      row.Bind(1,id); row.Bind(2,pos++); row.Bind(3,item.artist); row.Bind(4,item.album);
      row.Bind(5,item.title); row.Bind(6,item.disc); row.Bind(7,item.number);
      row.Bind(8,item.durationMs); row.Row();
      Require(sqlite3_reset(row.q)==SQLITE_OK);
    }
  }
  db.Exec("COMMIT");
}
std::vector<MediaSnapshot> LoadMediaSnapshots(const std::string& file,MediaFolderKind kind) {
  const int mode=Kind(kind);
  bool exists;
  CheckStore(file,exists);
  if (!exists) return {};
  Database db(file,false);
  sqlite3_limit(db.db,SQLITE_LIMIT_LENGTH,32768);
  db.Exec("BEGIN");
  Statement lists(db,"SELECT id,label,n FROM lists_v1 WHERE mode=? ORDER BY id");
  lists.Bind(1,mode);
  std::vector<MediaSnapshot> result;
  size_t total=0,count=0;
  while (lists.Row()) {
    const auto n=sqlite3_column_int64(lists.q,2);
    Require(n>0 && n<=int64_t(maxRows-count));
    count+=n;
    MediaSnapshot s{lists.Text(1),kind,{}};
    Folder(s.folder,total);
    Statement row(db,"SELECT pos,artist,album,title,disc,track,ms FROM rows_v1 WHERE list=? ORDER BY pos");
    row.Bind(1,sqlite3_column_int64(lists.q,0));
    while (row.Row()) {
      Require(int64_t(s.items.size())<n && sqlite3_column_int64(row.q,0)==int64_t(s.items.size()));
      MediaIndex::Item item{row.Text(1),row.Text(2),row.Text(3),sqlite3_column_int(row.q,4),
                             sqlite3_column_int(row.q,5),sqlite3_column_int64(row.q,6),s.items.size()};
      Validate(item,total);
      s.items.push_back(std::move(item));
    }
    Require(int64_t(s.items.size())==n);
    result.push_back(std::move(s));
  }
  return result;
}
}
