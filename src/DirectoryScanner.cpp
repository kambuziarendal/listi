// SPDX-License-Identifier: MIT
#include "BoardStatus.h"
#include "DirectoryScanner.h"
#include "MediaFolderHint.h"
#include "DirectoryFinalization.h"
#include "InspectorContent.h"
#include "UnavailableVolume.h"
#include "MountedVolumeScope.h"
#include "RemovableCopy.h"
#include "ReadWorker.h"
#include "Common.h"
#include "FileOperation.h"
#include "FileProperties.h"
#include "MusicRecognitionStore.h"
#include "Utf8Prefix.h"
#include "VirtualFile.h"
#include "Trash.h"
#include <Bitmap.h>
#include <Directory.h>
#include <Entry.h>
#include <MimeType.h>
#include <MessageRunner.h>
#include <NodeInfo.h>
#include <Path.h>
#include <Volume.h>
#include <VolumeRoster.h>
#include <algorithm>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <fs_info.h>
#include <fs_attr.h>
#include <map>
#include <optional>
#include <sys/stat.h>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DirectoryScanner"

namespace {
// Capture the mount while healthy. Failure handling must not look up the
// device or its root after a filesystem call has returned a hard I/O error.
struct ScanMount {
  dev_t device = -1;
  std::string root;

  explicit ScanMount(dev_t id = -1, const char *knownPath = nullptr) {
    fs_info info{};
    if (id >= 0 && !fs_stat_dev(id, &info) && Listi::IsWatchableVolume(info)) {
      device = id;
      root = Listi::CaptureMountRoot(id);
      if (root.empty() && knownPath)
        root = knownPath;
    }
  }

  bool BlockOnError(int error) const {
    if (device < 0 || !Listi::IsRemovableIOError(error))
      return false;
    Listi::InterruptedVolumes().Block(root, device);
    return true;
  }
};
// Only the board's exact, terminated BFS strings identify a lane.
const char *BoardStatusCell(BNode &node, bool &folderHasStoredStatus) {
  attr_info info;
  const auto result = node.GetAttrInfo(Listi::kBoardStatus, &info);
  if (result == B_ENTRY_NOT_FOUND)
    return "";
  if (result == B_OK) folderHasStoredStatus = true;
  char bytes[sizeof("In review")];
  if (result != B_OK || info.type != B_STRING_TYPE || info.size <= 0 ||
      info.size > off_t(sizeof(bytes)) ||
      node.ReadAttr(Listi::kBoardStatus, info.type, 0, bytes, info.size) != info.size)
    return B_TRANSLATE("Unrecognized");
  if (bytes[info.size - 1] != 0)
    return B_TRANSLATE("Unrecognized");
  const int lane = Listi::NamedBoardLane(std::string_view(bytes, size_t(info.size - 1)));
  return lane < 0 ? "Unrecognized" : Listi::kBoardLanes[lane];
}

void ReadLocalIcon(const entry_ref &ref, int32 pixels, BMessage &row) {
  BBitmap bitmap(BRect(0, 0, pixels - 1, pixels - 1), B_RGBA32);
  if (bitmap.InitCheck() == B_OK &&
      BNodeInfo::GetTrackerIcon(&ref, &bitmap, static_cast<icon_size>(pixels)) == B_OK)
    row.AddData("icon", B_RAW_TYPE, bitmap.Bits(), bitmap.BitsLength());
}

void ReadVirtualIcon(const std::string &name, bool directory, int32 pixels,
                     BMessage &row) {
  BMimeType mime(directory ? "application/x-vnd.Be-directory" : "application/octet-stream");
  BMimeType guessed;
  if (!directory && BMimeType::GuessMimeType(name.c_str(), &guessed) == B_OK)
    mime.SetTo(guessed.Type());
  BBitmap bitmap(BRect(0, 0, pixels - 1, pixels - 1), B_RGBA32);
  if (bitmap.InitCheck() == B_OK &&
      mime.GetIcon(&bitmap, static_cast<icon_size>(pixels)) == B_OK)
    row.AddData("icon", B_RAW_TYPE, bitmap.Bits(), bitmap.BitsLength());
}

// The optional header uses the same revision-checked regular-file reader
// as transfer previews. Never follow README links or block opening a FIFO.
bool AddReadmeNote(BMessage &done, int directory, const std::string &folder,
                   const char *name, const Listi::TransferControl &control) {
  struct stat st;
  if (fstatat(directory, name, &st, AT_SYMLINK_NOFOLLOW) || !S_ISREG(st.st_mode) || st.st_size <= 0)
    return false;
  constexpr size_t limit = 192;
  const size_t count = std::min<off_t>(limit, st.st_size);
  try {
    std::string prefix;
    Listi::ReadLocalPrefix(Listi::Join(folder, name), st, count,
        [&](const char *bytes, size_t n) { prefix.append(bytes, n); }, control);
    auto excerpt = Inspector::TextExcerpt(prefix, st.st_size > static_cast<off_t>(count));
    if (excerpt.empty()) return false;
    done.AddString("readmeName", name);
    done.AddString("readmeText", excerpt.c_str());
    return true;
  } catch (const std::runtime_error &) {
    return false; // A missing or unreadable note is not a directory error.
  }
}

constexpr uint32 kCheckGhostArchive = 'acgh';

// All source checks run on the directory reader, not the window thread. The
// node watch notices edits promptly; the lightweight path check also catches
// an ancestor being moved or access lost without an event on the archive inode.
struct ArchiveGhostWatch {
  Listi::GhostSnapshot plan;
  int64 serial;
  BMessenger reader;
  node_ref node;
  bool watching;
  BMessageRunner check;

  ArchiveGhostWatch(Listi::GhostSnapshot snapshot, int64 generation, BMessenger target)
      : plan(std::move(snapshot)), serial(generation), reader(target),
        node{plan->archive->files.front().device,
             plan->archive->files.front().inode},
        watching(watch_node(&node, B_WATCH_NAME | B_WATCH_STAT | B_WATCH_INTERIM_STAT, reader) == B_OK),
        check(reader, BMessage(kCheckGhostArchive), 1000000) {}
  ~ArchiveGhostWatch() {
    if (watching) watch_node(&node, B_STOP_WATCHING, reader);
  }
  bool Current() const {
    const auto &source = plan->archive->files.front();
    const auto &volumes = Listi::InterruptedVolumes();
    if (check.InitCheck() != B_OK || volumes.ContainsDevice(source.device) ||
        volumes.ContainsResolved(source.path) || access(source.path.c_str(), R_OK) != 0) return false;
    try {
      plan->archive->Verify();
      return true;
    } catch (const std::runtime_error &) {
      return false;
    }
  }
};

class Scanner : public Listi::ReadWorker {
  BMessenger target;
  std::shared_ptr<std::atomic<int64>> generation;
  std::shared_ptr<DirectoryScanDelivery> delivery;

  std::shared_ptr<DirectoryWatch> watch;
  std::shared_ptr<Listi::GhostFeed> ghosts;

  std::unique_ptr<ArchiveGhostWatch> archiveWatch;
  bool CheckGhostArchive() {
    if (!archiveWatch) return false;
    if (generation->load() != archiveWatch->serial || ghosts->Read().second != archiveWatch->plan) {
      archiveWatch.reset();
      return false;
    }
    if (archiveWatch->Current()) return true;
    // Only revoke the snapshot that failed, never a newer dialog's result.
    if (ghosts->Revoke(archiveWatch->plan)) {
      BMessage clear(kGhostPlanChanged);
      clear.AddInt64("serial", archiveWatch->serial);
      Send(clear, archiveWatch->serial);
    }
    archiveWatch.reset();
    return false;
  }

  void ReadComparisonGhosts(const BMessage &request) {
    if (!ghosts) return;
    const int64 serial = request.GetInt64("serial", -1);
    const std::string path = request.GetString("path", "");
    const auto [version, plan] = ghosts->Read();
    if (!plan || !plan->Current() || version != request.GetInt64("version", -1) || generation->load() != serial) return;
    const auto found = plan->folders.find(path);
    if (found == plan->folders.end()) return;
    if (plan->archive) {
      if (!archiveWatch || archiveWatch->serial != serial || archiveWatch->plan != plan) {
        archiveWatch.reset();
        archiveWatch = std::make_unique<ArchiveGhostWatch>(plan, serial, BMessenger(this));
      }
      if (!CheckGhostArchive()) return;
    }
    const auto &folder = found->second;
    const auto &volumes = Listi::InterruptedVolumes();
    if (volumes.ContainsResolved(path) || volumes.ContainsDevice(folder.device)) return;
    BMessage reply(kComparisonGhostRows);
    reply.AddInt64("serial", serial);
    reply.AddInt64("version", version);
    if (plan->github) reply.AddBool("githubSnapshot", true);
    if (plan->ftp && reply.AddInt64("ftpCompared", plan->ftpCompared) != B_OK) return;
    try {
      Listi::PinnedDirectory dir(path, folder.device, folder.node);
      int displayed = 0;
      for (const auto &marked : folder.names) {
        if (generation->load() != serial || volumes.ContainsDevice(folder.device)) return;
        const auto name = marked.back() == '/' ? marked.substr(0, marked.size() - 1) : marked;
        struct stat current;
        if (!fstatat(dir.Descriptor(), name.c_str(), &current, AT_SYMLINK_NOFOLLOW) || errno != ENOENT)
          continue;
        if (displayed == 128) {
          reply.AddBool("more", true);
          break;
        }
        if (reply.AddString("missing", marked.c_str()) != B_OK) return;
        ++displayed;
      }
      dir.Verify();
      if (plan->Current() && (!plan->archive || CheckGhostArchive())) Send(reply, serial);
    } catch (const std::runtime_error &) {
      // A replaced/inaccessible folder receives no placeholders.
    }
  }

  bool Send(BMessage &message, int64 serial) {
    if (message.GetInt64("serial", -1) != serial)
      return false;
    for (int attempt = 0; attempt < 3 && generation->load() == serial;
         ++attempt) {
      status_t status =
          target.SendMessage(&message, (BHandler *)nullptr, 100000);
      if (status == B_OK)
        return true;
      if (status != B_TIMED_OUT && status != B_WOULD_BLOCK &&
          status != B_INTERRUPTED)
        break;
    }
    return false;
  }
  void Complete(BMessage &message, int64 serial) {
    if (!Send(message, serial) && delivery && generation->load() == serial)
      delivery->failedSerial.store(serial);
  }

public:
  Scanner(BMessenger t, std::shared_ptr<std::atomic<int64>> g,
          std::shared_ptr<DirectoryScanDelivery> d, std::shared_ptr<DirectoryWatch> w,
          std::shared_ptr<Listi::GhostFeed> feed)
      : ReadWorker("directory reader"), target(t), generation(g), delivery(d), watch(w), ghosts(std::move(feed)) {}
  void MessageReceived(BMessage *m) override {
    if (m->what == kCheckGhostArchive || m->what == B_NODE_MONITOR) {
      CheckGhostArchive();
      return;
    }
    if (m->what == kReadComparisonGhosts) {
      ReadComparisonGhosts(*m);
      return;
    }
    if (m->what == kReadVisibleIcon) {
      const int64 serial = m->GetInt64("serial", -1);
      if (generation->load() != serial)
        return;
      const char *path = m->GetString("path", "");
      const int32 pixels = m->GetInt32("iconSize", 16);
      BMessage reply(kVisibleIconReady);
      reply.AddInt64("serial", serial);
      reply.AddString("path", path);
      reply.AddInt32("iconSize", pixels);
      if ((pixels == 16 || pixels == 96) &&
          !Listi::InterruptedVolumes().ContainsResolved(path) &&
          !Listi::InterruptedVolumes().ContainsDevice(m->GetInt64("device", -1))) {
        if (Listi::IsVirtual(path)) {
          ReadVirtualIcon(m->GetString("name", ""), m->GetBool("directory", false), pixels, reply);
        } else {
          const ScanMount mount(m->GetInt64("device", -1));
          struct stat st, resolved;
          entry_ref ref;
          if (lstat(path, &st) != 0) {
            mount.BlockOnError(errno);
          } else if (st.st_dev == m->GetInt64("device", -1) &&
              st.st_ino == m->GetInt64("node", -1) && stat(path, &resolved) == 0 &&
              (S_ISDIR(resolved.st_mode) || S_ISREG(resolved.st_mode)) &&
              get_ref_for_path(path, &ref) == B_OK)
            ReadLocalIcon(ref, pixels, reply);
        }
      }
      while (generation->load() == serial) {
        const auto status = target.SendMessage(&reply, (BHandler *)nullptr, 50000);
        if (status != B_TIMED_OUT && status != B_WOULD_BLOCK && status != B_INTERRUPTED)
          break;
      }
      return;
    }
    if (m->what != kScan) {
      BLooper::MessageReceived(m);
      return;
    }
    int64 serial = m->GetInt64("serial", 0);
    if (generation->load() != serial)
      return;
    BString path = m->GetString("path", "");
    if (Listi::InterruptedVolumes().ContainsResolved(path.String())) {
      BMessage failed(kScanDone);
      failed.AddInt64("serial", serial);
      failed.AddString("path", path);
      failed.AddString("error", Listi::kUnavailableVolumeText);
      Complete(failed, serial);
      return;
    }
    bool icons = m->GetBool("icons", true);
    int32 iconPixels = m->GetInt32("iconSize", 16);
    if (m->GetBool("trash", false)) {
      try {
        path = Listi::TrashDirectory(path.String(), true).c_str();
      } catch (const std::exception &error) {
        BMessage failed(kScanDone);
        failed.AddInt64("serial", serial);
        failed.AddString("path", path);
        failed.AddString("error", error.what());
        Complete(failed, serial);
        return;
      }
    }
    BMessage batch(kRows);
    batch.AddInt64("serial", serial);
    int count = 0;
    int64 total = 0;
    // A small first batch lets the pane draw before another screenful of
    // Tracker icons is decoded. Keep later batches large to limit UI work.
    int batchLimit = (icons || m->GetBool("firstScreen", false)) ? 8 : 80;
    bool deliveryFailed = false;
    auto send = [&]() {
      if (delivery && !delivery->ReserveBatch(*generation, serial)) {
        deliveryFailed = true;
        return;
      }
      if (!Send(batch, serial)) {
        if (delivery)
          delivery->ReleaseBatch(serial);
        deliveryFailed = true;
        return;
      }
      batch.MakeEmpty();
      batch.what = kRows;
      batch.AddInt64("serial", serial);
      count = 0;
      batchLimit = 80;
    };
    auto append = [&](const BMessage &item) {
      if (batch.AddMessage("entry", &item) != B_OK) {
        deliveryFailed = true;
        return;
      }
      ++total;
      if (++count == batchLimit)
        send();
    };
    bool hintPossible = false;
    std::vector<std::string> hintLeaves;
    bool boardVolume = false, folderHasStoredStatus = false;
    bool checkColumnPresets = false;
    const bool musicFields = m->GetBool("musicFields", false);
    int64 regularFiles = 0, audioFiles = 0, mailFiles = 0;
    std::string inspectionWarning, scanError;
    auto row = [&](const char *full, const char *label, bool parent = false,
                   int directory = -1, const struct stat *opened = nullptr,
                   const Listi::DiskListing *disk = nullptr, const ScanMount *mount = nullptr,
                   const BVolume *volume = nullptr) {
      if (deliveryFailed || generation->load() != serial ||
          Listi::InterruptedVolumes().Contains(full)) {
        if (directory >= 0) hintPossible = false;
        return;
      }
      struct stat st;
      if (directory < 0 ? lstat(full, &st)
                        : fstatat(directory, label, &st, AT_SYMLINK_NOFOLLOW)) {
        const int error = errno;
        if (directory >= 0) hintPossible = false;
        if (mount && mount->BlockOnError(error))
          return;
        if (parent && Listi::IsRemovableIOError(error))
          scanError = std::string("Cannot inspect parent directory: ") + strerror(error);
        if (directory >= 0 && error != ENOENT && inspectionWarning.empty())
          inspectionWarning = std::string("Incomplete listing. Could not inspect ") +
                              label + ": " + strerror(error);
        return;
      }
      if (generation->load() != serial)
        return;
      BMessage item;
      if (item.AddInt32("iconSize", iconPixels) != B_OK ||
          item.AddString("name", label) != B_OK ||
          item.AddString("path", full) != B_OK ||
          item.AddBool("parent", parent) != B_OK) {
        deliveryFailed = true;
        return;
      }
      if (hintPossible && directory >= 0) {
        if (hintLeaves.size() < 4096 && S_ISREG(st.st_mode) &&
            opened && st.st_dev == opened->st_dev)
          hintLeaves.emplace_back(label);
        else
          hintPossible = false;
      }
      bool link = S_ISLNK(st.st_mode);
      bool dir = S_ISDIR(st.st_mode);
      struct stat resolved;
      bool resolvedLink = false;
      if (link && !Listi::InterruptedVolumes().ContainsResolved(full)) {
        resolvedLink = (directory < 0 ? stat(full, &resolved)
                                      : fstatat(directory, label, &resolved, 0)) == 0;
        if (!resolvedLink && Listi::IsRemovableIOError(errno)) {
          // The target can be on another volume. Do not quarantine the
          // directory containing the link or probe the failed target again.
          scanError = std::string("Cannot resolve link while listing: ") + label;
          return;
        }
        if (resolvedLink)
          dir = S_ISDIR(resolved.st_mode);
      }
      const mode_t targetMode = resolvedLink ? resolved.st_mode : st.st_mode;
      if (item.AddInt32("kind", link ? 2 : dir ? 1 : 0) != B_OK ||
          item.AddBool("directory", dir) != B_OK ||
          item.AddInt64("device", st.st_dev) != B_OK ||
          item.AddInt64("node", st.st_ino) != B_OK ||
          item.AddInt64("size", st.st_size) != B_OK ||
          (!link && !dir && !S_ISREG(st.st_mode) && item.AddBool("sizeKnown", false) != B_OK) ||
          item.AddInt64("date", st.st_mtime) != B_OK ||
          item.AddInt32("nativeModifiedNanos", st.st_mtim.tv_nsec) != B_OK ||
          item.AddInt64("nativeChanged", st.st_ctim.tv_sec) != B_OK ||
          item.AddInt32("nativeChangedNanos", st.st_ctim.tv_nsec) != B_OK ||
          item.AddBool("modifiedKnown", true) != B_OK) {
        deliveryFailed = true;
        return;
      }
      if (volume && st.st_dev == volume->Device() && volume->IsReadOnly() &&
          item.AddBool("readOnlyVolume", true) != B_OK) {
        deliveryFailed = true;
        return;
      }
      // A boot partition still sorts with disks, but carries no unmount action.
      if (disk && st.st_dev == disk->mountedDevice &&
          (item.AddBool("partitionVolume", true) != B_OK ||
           (!disk->protectedVolume && !disk->partition.WriteTo(item)))) {
        deliveryFailed = true;
        return;
      }
      const bool cells = !parent && (S_ISREG(st.st_mode) || S_ISDIR(st.st_mode)) &&
                         m->HasString("attribute");
      const bool localIcon = icons && (S_ISREG(targetMode) || S_ISDIR(targetMode));
      const bool checkType = checkColumnPresets && !parent && S_ISREG(st.st_mode);
      if (checkType)
        ++regularFiles;
      if (cells || localIcon || checkType) {
        entry_ref ref;
        if (opened)
          ref = entry_ref(opened->st_dev, opened->st_ino, label);
        else if (BEntry(full, false).GetRef(&ref) != B_OK)
          ref = entry_ref();
        if ((cells || checkType) && ref.name) {
          BNode node(&ref);
          node_ref observed;
          bool same = node.GetNodeRef(&observed) == B_OK &&
                      observed.device == st.st_dev &&
                      observed.node == st.st_ino;
          bool audio = false;
          const bool musicFilename = Listi::IsMusicFilename(label);
          if (checkType && same) {
            char type[B_MIME_TYPE_LENGTH] = {};
            const bool hasType = BNodeInfo(&node).GetType(type) == B_OK && BMimeType::IsValid(type);
            audio = hasType && !strncasecmp(type, "audio/", 6);
            // Files on non-BFS volumes typically have no stored MIME type.
            if (audio || (musicFilename && (!hasType || !strcasecmp(type, "application/octet-stream"))))
              ++audioFiles;
            else if (hasType && (!strcasecmp(type, "text/x-email") || !strcasecmp(type, "text/x-partial-email") ||
                                 !strcasecmp(type, "message/rfc822")))
              ++mailFiles;
          }
          const bool readMusic = same && S_ISREG(st.st_mode) && musicFields && (audio || musicFilename);
          Listi::MusicTags chosen;
          if (readMusic) chosen = Listi::RecognizedMusicTags(full, st);
          std::optional<Listi::MusicTags> embedded;
          const char *key;
          // Up to four manual columns, four music fields and the board status.
          for (int32 i = 0;
               i < 9 && m->FindString("attribute", i, &key) == B_OK; ++i) {
            type_code type = 0;
            uint32 expected = 0;
            m->FindUInt32("expectedType", i, &expected);
            std::string cell;
            if (!strcmp(key, Listi::kBoardStatus)) {
              if (boardVolume && S_ISREG(st.st_mode)) {
                cell = same ? BoardStatusCell(node, folderHasStoredStatus) : "Unrecognized";
                type = B_STRING_TYPE;
              }
            } else {
              cell = same ? Listi::AttributeCell(node, key, &type, expected)
                          : expected ? "" : "(unavailable)";
            }
            if (readMusic && expected && strcmp(key, Listi::kBoardStatus)) {
              auto override = MusicValue(chosen, key);
              if (!override.empty()) {
                cell = std::move(override);
                type = expected;
              } else if (cell.empty()) {
                if (!embedded) embedded = Listi::ReadMusicTags(full, st);
                cell = MusicValue(*embedded, key);
                if (!cell.empty()) type = expected;
              }
              std::replace_if(cell.begin(), cell.end(),
                  [](char c) { return c == '\t' || c == '\r' || c == '\n'; }, ' ');
            }
            // Bound the BMessage batch even for large string attributes.
            if (cell.size() > Listi::AttributeColumnPreviewBytes) {
              cell.resize(Listi::Utf8PrefixBytes(cell, Listi::AttributeColumnPreviewBytes));
              cell += "…";
            }
            if (item.AddString("cell", cell.c_str()) != B_OK ||
                item.AddUInt32("cellType", type) != B_OK) {
              deliveryFailed = true;
              return;
            }
          }
        }
        // Tracker icon lookup may open the node. Never open a device, FIFO,
        // or a link to one just to display a directory listing.
        if (localIcon && ref.name) {
          ReadLocalIcon(ref, iconPixels, item);
        }
      }
      append(item);
    };
    BMessage done(kScanDone);
    done.AddInt64("serial", serial);
    if (Listi::IsVirtual(path.String())) {
      Listi::TransferControl control;
      control.proceed = [&] { return generation->load() == serial; };
      control.connectionAttempt = m->GetInt64("connectionAttempt", 0);
      auto virtualRow = [&](const Listi::FileEntry &entry,
                            bool parent = false) {
        BMessage item;
        if (item.AddInt32("iconSize", iconPixels) != B_OK ||
            item.AddString("name", parent ? ".." : entry.name.c_str()) != B_OK ||
            item.AddString("path", entry.path.c_str()) != B_OK ||
            item.AddBool("parent", parent) != B_OK ||
            item.AddBool("directory", entry.directory) != B_OK ||
            item.AddInt32("kind", entry.link ? 2 : entry.directory ? 1 : 0) != B_OK ||
            item.AddInt64("size", entry.size) != B_OK ||
            item.AddBool("sizeKnown", entry.sizeKnown) != B_OK ||
            item.AddInt64("date", entry.modified) != B_OK ||
            item.AddInt32("permissions", entry.permissionsKnown ? int32(entry.permissions) : -1) != B_OK ||
            item.AddBool("modifiedKnown", entry.modifiedKnown) != B_OK ||
            item.AddString("modifiedFraction", entry.modifiedFraction.c_str()) != B_OK ||
            item.AddString("providerIdentity", entry.providerIdentity.c_str()) != B_OK) {
          deliveryFailed = true;
          return;
        }
        if (icons)
          ReadVirtualIcon(entry.name, entry.directory, iconPixels, item);
        append(item);
      };
      try {
        auto location = Listi::ParseLocation(path.String());
        if (location.Archive() && location.path == "/" && !Listi::IsVirtual(location.archive)) {
          struct stat file;
          if (lstat(location.archive.c_str(), &file) == 0) {
            done.AddInt64("folderDevice", file.st_dev);
            done.AddInt64("folderNode", file.st_ino);
          }
        }
        if (Listi::InterruptedVolumes().ContainsResolved(path.String()))
          throw std::runtime_error(Listi::kUnavailableVolumeText);
        // A path-only listing must not be attributed to a different directory
        // at completion. Keep browsing possible when the parent cannot be probed,
        // but don't offer that unverified view as a transfer destination.
        Listi::FileEntry before;
        bool identified = false;
        if (!location.Archive() && !location.GitHub()) {
          try {
            identified = Listi::StatFile(path.String(), before, control) && before.directory && !before.link;
          } catch (const Listi::Cancelled &) {
            throw;
          } catch (const std::exception &) {}
        }
        control.listingWarning = &inspectionWarning;
        std::string fingerprint;
        auto entries = location.Archive() ? Listi::ListArchiveView(location, control, fingerprint)
                                          : Listi::ListFiles(path.String(), control);
        if (identified) {
          if (!before.providerIdentity.empty()) {
            Listi::FileEntry after;
            if (!Listi::StatFile(path.String(), after, control) || !after.directory || after.link ||
                before.providerIdentity != after.providerIdentity)
              throw std::runtime_error("Network folder changed during listing. Reload it.");
          }
          if (done.AddString("remoteFolderId", before.providerIdentity.c_str()) != B_OK)
            throw std::runtime_error("Cannot retain the displayed network folder identity.");
        }
        if (location.Archive() && (fingerprint.empty() ||
            done.AddString("archiveVersion", fingerprint.c_str()) != B_OK))
          throw std::runtime_error("Cannot identify the listed archive. Reload and select again.");
        if (control.connectionAttempt) {
          control.Check();
          Listi::FinishConnectionAttempt(path.String(), control.connectionAttempt, true);
        }
        auto parent = Listi::ParentLocation(path.String());
        if (parent != path.String()) {
          Listi::FileEntry entry;
          entry.path = parent;
          entry.directory = true;
          virtualRow(entry, true);
        }
        for (auto &entry : entries) {
          control.Check();
          if (deliveryFailed)
            break;
          virtualRow(entry);
        }
      } catch (const Listi::Cancelled &) {
        if (control.connectionAttempt)
          Listi::FinishConnectionAttempt(path.String(), control.connectionAttempt, false);
        return;
      } catch (const std::exception &error) {
        if (control.connectionAttempt)
          Listi::FinishConnectionAttempt(path.String(), control.connectionAttempt, false);
        scanError = error.what();
      }
    } else if (path == "@disks") {
      // Subscribe before enumerating so changes during the scan aren't lost.
      if (watch && watch->InstallDisks(serial, target) != B_OK)
        done.AddBool("watchFailed", true);
      std::map<int32, Listi::DiskListing> mounted;
      Listi::VisitDiskPartitions([&](const Listi::DiskListing &disk) {
        if (deliveryFailed || generation->load() != serial)
          return true;
        if (disk.mountedDevice >= 0) {
          mounted.emplace(disk.mountedDevice, disk);
          return false;
        }
        BMessage item;
        const auto key = "@partition/" + std::to_string(disk.partition.id);
        if (item.AddString("name", (disk.name + " (unmounted)").c_str()) != B_OK ||
            item.AddString("path", key.c_str()) != B_OK ||
            item.AddBool("sizeKnown", false) != B_OK ||
            item.AddBool("unmountedDisk", true) != B_OK ||
            !disk.partition.WriteTo(item)) {
          deliveryFailed = true;
          return true;
        }
        append(item);
        return false;
      });
      BVolumeRoster roster;
      BVolume volume;
      while (!deliveryFailed && generation->load() == serial &&
             roster.GetNextVolume(&volume) == B_OK) {
        if (Listi::InterruptedVolumes().ContainsDevice(volume.Device()))
          continue;
        BDirectory root;
        BEntry e;
        BPath p;
        char name[B_FILE_NAME_LENGTH];
        if (volume.GetRootDirectory(&root) == B_OK &&
            root.GetEntry(&e) == B_OK && e.GetPath(&p) == B_OK &&
            volume.GetName(name) == B_OK) {
          const auto disk = mounted.find(volume.Device());
          const ScanMount scope(volume.Device(), p.Path());
          row(p.Path(), name, false, -1, nullptr,
              disk != mounted.end() ? &disk->second : nullptr, &scope, &volume);
        }
      }
    } else {
      char resolved[PATH_MAX];
      if (!realpath(path.String(), resolved)) {
        scanError = strerror(errno);
      } else if (m->HasInt64("expectedFolderDevice") && path != resolved) {
        scanError = "Linked folder path changed before opening.";
      } else if (Listi::InterruptedVolumes().Contains(resolved)) {
        scanError = Listi::kUnavailableVolumeText;
      } else {
        if (generation->load() != serial)
          return;
        path = resolved;
        DIR *dir = opendir(path.String());
        if (!dir)
          scanError = strerror(errno);
        else {
          struct stat opened;
          const bool identified = fstat(dirfd(dir), &opened) == 0;
          if (m->HasInt64("expectedFolderDevice") &&
              (!identified || opened.st_dev != m->GetInt64("expectedFolderDevice", -1) ||
               int64(opened.st_ino) != m->GetInt64("expectedFolderNode", -1))) {
            closedir(dir);
            done.AddString("path", path);
            done.AddString("error", "Linked folder changed before opening.");
            Complete(done, serial);
            return;
          }
          const ScanMount mount(identified ? opened.st_dev : -1, path.String());
          if (identified) {
            fs_info info;
            const bool checkHints = m->GetBool("checkMediaHint", false);
            const bool presets = m->GetBool("checkColumnPresets", false);
            const bool local = (presets || checkHints) && !fs_stat_dev(opened.st_dev, &info) &&
                               !(info.flags & B_FS_IS_SHARED);
            checkColumnPresets = presets && local;
            hintPossible = checkHints && local && (info.flags & B_FS_HAS_ATTR) &&
                           !(info.flags & B_FS_IS_READONLY) && !strcmp(info.fsh_name, "bfs") &&
                           (opened.st_mode & 0222) && access(path.String(), W_OK | X_OK) == 0;
            boardVolume = checkColumnPresets && (info.flags & B_FS_HAS_ATTR) && !strcmp(info.fsh_name, "bfs");
            done.AddInt64("folderDevice", opened.st_dev);
            done.AddInt64("folderNode", opened.st_ino);
          }
          if (watch) {
            node_ref ref;
            status_t status = B_ERROR;
            if (identified) {
              ref.device = opened.st_dev;
              ref.node = opened.st_ino;
              status = watch->Install(serial, ref, target);
            }
            if (status != B_OK)
              done.AddBool("watchFailed", true);
          }
          if (generation->load() == serial && path != "/") {
            std::string parent = path.String();
            parent = parent.substr(0, parent.find_last_of('/'));
            if (parent.empty())
              parent = "/";
            // At a mount root ".." belongs to a different filesystem.
            row(parent.c_str(), "..", true, -1, nullptr, nullptr,
                !mount.root.empty() && mount.root != path.String() ? &mount : nullptr);
          }
          // A copy can latch the device before its completion reaches the
          // pane. Dropping individual rows is not enough: readdir itself
          // enters the filesystem, as does the final identity check.
          const auto blocked = [&] {
            auto &volumes = Listi::InterruptedVolumes();
            return (identified && volumes.ContainsDevice(opened.st_dev)) ||
                   volumes.Contains(path.String());
          };
          const int32 previewLimit = m->GetInt32("previewLimit", 0);
          int32 previewEntries = 0;
          bool hasMarkdown = false, hasText = false;
          while (!deliveryFailed && scanError.empty() && generation->load() == serial && !blocked()) {
            errno = 0;
            auto e = readdir(dir);
            if (!e) {
              const int error = errno;
              if (error && !mount.BlockOnError(error))
                scanError = strerror(error);
              break;
            }
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, ".."))
              continue;
            // Haiku readdir resolves covered mountpoints. Attribute a lookup
            // failure to that entry's device, not to the containing folder.
            const auto full = Listi::Join(path.String(), e->d_name);
            if (Listi::InterruptedVolumes().ContainsDevice(e->d_dev)) {
              hintPossible = false;
              continue;
            }
            if (Listi::IsListiPrivateEntry(full)) {
              hintPossible = false;
              continue;
            }
            if (previewLimit > 0 && previewEntries++ >= previewLimit) {
              done.AddBool("limited", true);
              break;
            }
            if (!strcmp(e->d_name, "README.md")) hasMarkdown = true;
            if (!strcmp(e->d_name, "README.txt")) hasText = true;
            const ScanMount other(identified && e->d_dev != opened.st_dev ? e->d_dev : -1,
                                  full.c_str());
            row(full.c_str(), e->d_name, false, dirfd(dir), identified ? &opened : nullptr,
                nullptr, identified && e->d_dev == opened.st_dev ? &mount : &other);
          }
          if ((hasMarkdown || hasText) && m->GetBool("readme", false) &&
              !deliveryFailed && scanError.empty() && identified && !blocked() && generation->load() == serial) {
            Listi::TransferControl control;
            control.proceed = [&] { return generation->load() == serial && !blocked(); };
            try {
              if ((!hasMarkdown || !AddReadmeNote(done, dirfd(dir), path.String(), "README.md", control)) &&
                  hasText && control.proceed())
                AddReadmeNote(done, dirfd(dir), path.String(), "README.txt", control);
            } catch (const Listi::Cancelled &) {
              // The scan's normal cancellation/unavailable-volume handling follows.
            }
          }
          if (hintPossible && !deliveryFailed && !previewLimit && scanError.empty() &&
              inspectionWarning.empty() && !blocked() && generation->load() == serial) {
            try {
              const auto suggestion = Listi::SuggestMediaFolderKind(hintLeaves);
              if (suggestion != Listi::MediaFolderKind::None &&
                  Listi::ReadStoredMediaFolderKind(dirfd(dir)) == Listi::MediaFolderKind::None)
                done.AddInt32("mediaHint", int32(suggestion));
            } catch (const std::exception &) {
              // An unavailable suggestion must never prevent directory browsing.
            }
          }
          closedir(dir);
          if (generation->load() != serial)
            return;
          struct stat named;
          if (blocked()) {
            count = 0;
            scanError = Listi::kUnavailableVolumeText;
          } else if (identified && scanError.empty()) {
            if (stat(path.String(), &named) != 0) {
              scanError = mount.BlockOnError(errno) ? Listi::kUnavailableVolumeText
                  : "Folder changed while reading. Reload to try again.";
            } else if (named.st_dev != opened.st_dev || named.st_ino != opened.st_ino)
              scanError = "Folder changed while reading. Reload to try again.";
          }
        }
      }
    }
    if (generation->load() == serial) {
      if (count && !deliveryFailed)
        send();
      if (deliveryFailed)
        scanError = "Directory delivery failed. Reload to try again.";
      if (!inspectionWarning.empty() &&
          done.AddString("inspectionWarning", inspectionWarning.c_str()) != B_OK)
        scanError = "Incomplete directory listing. Reload to try again.";
      if (checkColumnPresets && inspectionWarning.empty()) {
        if (audioFiles > regularFiles / 2) done.AddUInt32("columnPreset", kMusicColumns);
        else if (mailFiles > regularFiles / 2) done.AddUInt32("columnPreset", kMailColumns);
      }
      if (folderHasStoredStatus && done.AddBool("storedBoardStatus", true) != B_OK)
        scanError = "Incomplete directory listing. Reload to try again.";
      if (scanError.empty())
        done.AddInt64("rowTotal", total);
      else
        done.AddString("error", scanError.c_str());
      done.AddString("path", path);
      Complete(done, serial);
    }
  }
};
}
Listi::ReadWorker *
CreateDirectoryScanner(BMessenger target,
                       std::shared_ptr<std::atomic<int64>> generation,
                       std::shared_ptr<DirectoryScanDelivery> delivery,
                       std::shared_ptr<DirectoryWatch> watch, std::shared_ptr<Listi::GhostFeed> ghosts) {
  return new Scanner(target, generation, delivery, watch, std::move(ghosts));
}
