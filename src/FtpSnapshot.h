// SPDX-License-Identifier: MIT
#pragma once
#include "VirtualFile.h"
#include "Sha256.h"
#include <algorithm>
#include <atomic>
#include <mutex>

namespace Listi {
// FTP has no tree revision. Observe the complete MLSD inventories that a
// comparison actually read, and invalidate them on contradictory foreground
// evidence. No stored credentials, extra listings or polling.
inline std::atomic<uint64_t> ftpSnapshotChanges{0};
struct FtpSourceView {
  explicit FtpSourceView(const Location &source)
      : authority(source.CanonicalAuthority()), path(source.path) {}
  const std::string authority, path;
  std::atomic<bool> present{true};
  void Leave() {
    if (present.exchange(false)) ++ftpSnapshotChanges;
  }
};

class FtpSnapshot {
  const std::string authority, root;
  std::map<std::string, std::string> listings;
  std::shared_ptr<const FtpSourceView> sourceView;
  std::atomic<bool> valid{true};
  inline static std::mutex lock;
  inline static std::vector<std::weak_ptr<FtpSnapshot>> active;
  explicit FtpSnapshot(const Location &source)
      : authority(source.CanonicalAuthority()), root(source.path) {}
  bool Covers(const std::string &path) const {
    return root == "/" || path == root ||
           (path.size() > root.size() && path.compare(0, root.size(), root) == 0 && path[root.size()] == '/');
  }
  void Invalidate() {
    if (valid.exchange(false)) ++ftpSnapshotChanges;
  }

  // Only in-process comparisons consume this fingerprint. Length-prefix the
  // exact name/identity and compare known metadata, independent of row order.
  static std::string Fingerprint(const std::vector<FileEntry> &rows) {
    std::vector<const FileEntry *> sorted;
    sorted.reserve(rows.size());
    for (const auto &row : rows) sorted.push_back(&row);
    std::sort(sorted.begin(), sorted.end(), [](auto a, auto b){ return a->name < b->name; });
    Sha256 hash;
    auto number = [&](auto value) { hash.Update(&value, sizeof(value)); };
    auto text = [&](const std::string &s){ number(s.size()); hash.Update(s.data(), s.size()); };
    const std::string *last = nullptr;
    for (const auto *row : sorted) {
      if (last && *last == row->name) return {}; // Duplicate names do not establish a complete listing.
      last = &row->name;
      text(row->name);
      number(row->directory); number(row->link);
      number(row->sizeKnown); if (row->sizeKnown) number(row->size);
      number(row->modifiedKnown);
      if (row->modifiedKnown) { number(row->modified); text(row->modifiedFraction); }
      number(row->permissionsKnown); if (row->permissionsKnown) number(row->permissions);
      text(row->providerIdentity);
    }
    return hash.Finish();
  }
public:
  using Readers = std::vector<std::shared_ptr<FtpSnapshot>>;
  static std::shared_ptr<FtpSnapshot> Start(const Location &source) {
    auto snapshot = std::shared_ptr<FtpSnapshot>(new FtpSnapshot(source));
    std::lock_guard<std::mutex> guard(lock);
    active.erase(std::remove_if(active.begin(), active.end(), [](auto &p){ return p.expired(); }), active.end());
    active.emplace_back(snapshot);
    return snapshot;
  }
  static Readers Watching(const Location &source, bool wholeServer = false) {
    Readers readers;
    std::lock_guard<std::mutex> guard(lock);
    const auto route = source.CanonicalAuthority();
    for (auto &weak : active)
      if (auto p = weak.lock(); p && p->valid && (!p->sourceView || p->sourceView->present) &&
          p->authority == route && (wholeServer || p->Covers(source.path)))
        readers.push_back(std::move(p));
    return readers;
  }
  // Take readers before I/O: a late reply cannot invalidate a comparison
  // begun after that request, or silently establish its starting inventory.
  static void Listed(const Readers &readers, const Location &dir, const std::vector<FileEntry> &rows,
                     bool typed, FtpSnapshot *collecting) {
    if (readers.empty()) return;
    const auto fingerprint = typed ? Fingerprint(rows) : std::string();
    std::lock_guard<std::mutex> guard(lock);
    for (const auto &p : readers) {
      if (!p->valid) continue;
      auto previous = p->listings.find(dir.path);
      if (previous == p->listings.end() && p.get() != collecting) continue;
      if (fingerprint.empty() || (previous != p->listings.end() && previous->second != fingerprint))
        p->Invalidate();
      else if (previous == p->listings.end())
        p->listings.emplace(dir.path, fingerprint);
    }
  }
  static void Failed(const Readers &readers, const std::string *path = nullptr) {
    for (const auto &p : readers)
      if (!path || p->Covers(*path)) p->Invalidate();
  }
  bool Bind(const std::shared_ptr<const FtpSourceView> &view) {
    std::lock_guard<std::mutex> guard(lock);
    if (!view || !view->present || view->authority != authority || view->path != root) {
      Invalidate();
      return false;
    }
    sourceView = view;
    return valid;
  }
  bool Current() const {
    std::lock_guard<std::mutex> guard(lock);
    return valid && !listings.empty() && (!sourceView || sourceView->present);
  }
};
}
