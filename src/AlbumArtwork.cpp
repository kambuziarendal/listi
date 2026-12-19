// SPDX-License-Identifier: MIT
#include "AlbumArtwork.h"
#include "SpokenCover.h"
#include "Album.h"
#include "DirectoryFinalization.h"
#include "InspectorContent.h"
#include "PluginLoader.h"
#include "VirtualFile.h"
#include <Bitmap.h>
#include <fs_info.h>
#include <algorithm>
#include <charconv>
#include <filesystem>
#include <map>
#include <mutex>
#include <strings.h>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AlbumArtwork"


namespace Listi {
namespace fs = std::filesystem;

CoverView::CoverView(const char *name, float side)
    : BView(name, B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE) {
  SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
  SetExplicitMinSize(BSize(side, side));
  SetExplicitMaxSize(BSize(side, side));
  SetExplicitAlignment(BAlignment(B_ALIGN_LEFT, B_ALIGN_TOP));
  SetToolTip(B_TRANSLATE("Local album artwork"));
}

void CoverView::SetCover(const BBitmap *value) {
  image = value;
  Invalidate();
}

void CoverView::Draw(BRect) {
  if (!image) return;
  const BRect area = Bounds(), source = image->Bounds();
  const float width = source.Width() + 1, height = source.Height() + 1;
  const float scale = std::min((area.Width() + 1) / width, (area.Height() + 1) / height);
  BRect target(0, 0, width * scale - 1, height * scale - 1);
  target.OffsetBy((area.Width() - target.Width()) / 2, (area.Height() - target.Height()) / 2);
  DrawBitmap(image, target);
}

int AlbumDiscFolder(const std::string &name) {
  for (const std::string_view prefix : {"cd", "disc", "disk"}) {
    if (strncasecmp(name.c_str(), prefix.data(), prefix.size())) continue;
    std::string_view suffix(name);
    suffix.remove_prefix(prefix.size());
    while (!suffix.empty() && suffix.front() == ' ') suffix.remove_prefix(1);
    int n = 0;
    const auto result = std::from_chars(suffix.data(), suffix.data() + suffix.size(), n);
    return result.ec == std::errc{} && result.ptr == suffix.data() + suffix.size() && n > 0 ? n : 0;
  }
  return 0;
}

int AlbumCoverPriority(const std::string &name) {
  const auto *plugin = MediaPlugin();
  return plugin ? plugin->coverPriority(name.c_str()) : 99;
}

std::vector<uint8_t> ReadCoverFile(const std::string &path, const struct stat &file,
                                   const TransferControl &control) {
  std::vector<uint8_t> bytes;
  if (!S_ISREG(file.st_mode) || file.st_size <= 0 ||
      uint64_t(file.st_size) > Inspector::ComparisonImageLimit) return bytes;
  ReadLocalPrefix(path, file, size_t(file.st_size), [&](const char *data, size_t n) {
    bytes.insert(bytes.end(), data, data + n);
  }, control);
  return bytes;
}

std::unique_ptr<BBitmap> DecodeCover(const std::vector<uint8_t> &bytes, const TransferControl &control) {
  if (!MediaPlugin() || bytes.empty() || bytes.size() > Inspector::ComparisonImageLimit) return nullptr;
  try {
    return Inspector::DecodeComparisonImage(
        {reinterpret_cast<const char *>(bytes.data()), bytes.size()}, control);
  } catch (const std::exception &) {
    control.Check();
    return nullptr; // Optional, but not a usable image.
  }
}

namespace {
std::unique_ptr<BBitmap> LocalCover(const std::vector<uint8_t> &bytes,
                                    const TransferControl &control, CoverStatus &status) {
  control.Check();
  if (bytes.empty() || !MediaPlugin()) return nullptr;
  if (bytes.size() > Inspector::ComparisonImageLimit) {
    status = CoverStatus::TooLarge;
    return nullptr;
  }
  try {
    auto image = DecodeArtworkImage({reinterpret_cast<const char *>(bytes.data()), bytes.size()}, control);
    control.Check();
    status = image ? CoverStatus::Found : CoverStatus::Unsupported;
    return image;
  } catch (const std::length_error &) {
    status = CoverStatus::TooLarge;
  } catch (const std::exception &) {
    status = CoverStatus::Invalid;
  }
  control.Check();
  return nullptr;
}
}

std::unique_ptr<BBitmap> DecodeAlbumCover(const Album &album, const TransferControl &control,
                                          CoverStatus &status) {
  status = album.largeCover ? CoverStatus::TooLarge :
           album.coverCandidate ? CoverStatus::Invalid : CoverStatus::Missing;
  auto image = LocalCover(album.cover, control, status);
  if (!image && !album.embeddedFallback.empty())
    image = LocalCover(album.embeddedFallback, control, status);
  return image;
}

namespace {
// The last explicitly fetched, usable image only. No network client or persistent cache.
struct EditionArt {
  std::string folder, release;
  dev_t device;
  ino_t inode;
  bool embeddedCoverCandidate;
  std::map<std::string, std::string> stamps;
  std::vector<uint8_t> bytes;
};
std::mutex cacheLock;
std::shared_ptr<const EditionArt> cached;

struct Candidate {
  fs::path path;
  struct stat file;
  int priority;
};

// Additional artwork is optional. Bound enumeration, tag reads and decodes independently
// of the existing twelve-row peek listing, and never probe stream duration or fingerprint.
constexpr size_t kEntryLimit = 512, kPictureProbes = 8;
struct Probe {
  const TransferControl &control;
  dev_t device;
  std::vector<Candidate> audio, covers, directories;
  size_t entries = 0;
  bool complete = true;

  void Scan(const fs::path &folder, ino_t inode, bool top, const std::string* spoken=nullptr) {
    PinnedDirectory pinned(folder.string(), device, inode);
    for (const auto &entry : fs::directory_iterator(folder)) {
      control.Check();
      if (++entries > kEntryLimit) { complete = false; break; }
      const auto &path = entry.path();
      const auto name = path.filename().string();
      struct stat st;
      if (lstat(path.c_str(), &st) != 0) { complete = false; continue; }
      if (st.st_dev != device) continue;
      if (top && S_ISDIR(st.st_mode) && AlbumDiscFolder(name))
        directories.push_back({path, st, 0});
      if (!S_ISREG(st.st_mode)) continue;
      if (IsMusicFilename(name)) audio.push_back({path, st, 0});
      else if (top) {
        int priority = AlbumCoverPriority(name);
        if (spoken) priority=SpokenCoverRank(name,*spoken,priority,st,device);
        if (priority < 99) covers.push_back({path, st, priority});
      }
    }
    pinned.Verify("peek folder");
  }
};

bool Unchanged(const Candidate &item) {
  struct stat now;
  return !lstat(item.path.c_str(), &now) && MusicFileStamp(now) == MusicFileStamp(item.file);
}
}

void RememberEditionCover(const std::string &folder, const std::string &release,
                          const std::vector<AlbumTrack> &tracks, bool embeddedCoverCandidate,
                          std::vector<uint8_t> bytes) {
  if (bytes.empty() || release.empty() || tracks.empty() || tracks.size() > kEntryLimit) return;
  auto art = std::make_shared<EditionArt>();
  struct stat root;
  if (lstat(folder.c_str(), &root) || !S_ISDIR(root.st_mode)) return;
  art->folder = folder;
  art->device = root.st_dev;
  art->inode = root.st_ino;
  art->embeddedCoverCandidate = embeddedCoverCandidate;
  art->release = release;
  art->bytes = std::move(bytes);
  for (const auto &track : tracks) {
    if (track.edition.releaseId != release) return;
    art->stamps.emplace(track.source.path, track.source.stamp);
  }
  std::lock_guard<std::mutex> lock(cacheLock);
  cached = std::move(art);
}

static std::unique_ptr<BBitmap> ReadSidecar(Probe& scan, const PinnedDirectory& root,
                                            const TransferControl& control) {
  std::sort(scan.covers.begin(), scan.covers.end(), [](const Candidate &a, const Candidate &b) {
    return a.priority == b.priority ? a.path < b.path : a.priority < b.priority;
  });
  CoverStatus status{};
  // A broken preferred image must not hide the next usable one.
  for (size_t i = 0; i < std::min(kPictureProbes, scan.covers.size()); ++i) {
    control.Check();
    const auto &item = scan.covers[i];
    std::unique_ptr<BBitmap> image;
    try { image = LocalCover(ReadCoverFile(item.path.string(), item.file, control), control, status); }
    catch (const std::runtime_error &) { control.Check(); }
    if (image && Unchanged(item)) { root.Verify("peek folder"); return image; }
  }
  return nullptr;
}

std::unique_ptr<BBitmap> ReadSpokenCover(const std::string& audio, const std::string& stamp,
                                         const TransferControl& control) {
  control.Check();
  struct stat file{}, dir{};
  fs_info info{};
  const fs::path path(audio);
  const auto folder=path.parent_path();
  if (!MediaPlugin() || !path.is_absolute() || lstat(audio.c_str(),&file)
      || !S_ISREG(file.st_mode) || MusicFileStamp(file)!=stamp
      || lstat(folder.c_str(),&dir) || !S_ISDIR(dir.st_mode) || file.st_dev!=dir.st_dev
      || fs_stat_dev(dir.st_dev,&info)!=B_OK || (info.flags&B_FS_IS_SHARED)) return nullptr;
  PinnedDirectory root(folder.string(),dir.st_dev,dir.st_ino);
  Probe scan{control,dir.st_dev};
  const auto stem=path.stem().string();
  scan.Scan(folder,dir.st_ino,true,&stem);
  auto image=ReadSidecar(scan,root,control);
  control.Check();
  if (lstat(audio.c_str(),&file) || MusicFileStamp(file)!=stamp) return nullptr;
  root.Verify("spoken folder");
  return image;
}

std::unique_ptr<BBitmap> ReadPeekCover(const std::string &folder, dev_t device, ino_t inode,
                                      const TransferControl &control, bool &fromEdition) {
  fromEdition = false;
  if (!MediaPlugin()) return nullptr;
  fs_info info;
  if (fs_stat_dev(device, &info) != B_OK || (info.flags & B_FS_IS_SHARED)) return nullptr;
  PinnedDirectory root(folder, device, inode);
  struct stat original;
  if (fstat(root.Descriptor(), &original)) return nullptr;
  Probe scan{control, device};
  scan.Scan(folder, inode, true);
  if (auto image=ReadSidecar(scan,root,control)) return image;
  CoverStatus status{};
  for (const auto &dir : scan.directories) {
    if (scan.entries > kEntryLimit) break;
    control.Check();
    scan.Scan(dir.path, dir.file.st_ino, false);
  }
  std::sort(scan.audio.begin(), scan.audio.end(), [](const Candidate &a, const Candidate &b) {
    return a.path < b.path;
  });
  for (size_t i = 0; i < std::min(kPictureProbes, scan.audio.size()); ++i) {
    control.Check();
    const auto &item = scan.audio[i];
    auto image = LocalCover(ReadAlbumTags(item.path.string(), item.file).cover, control, status);
    if (image && Unchanged(item)) { root.Verify("peek folder"); return image; }
  }
  // Unknown local artwork, incomplete enumeration, a changed file or a mixed
  // release cannot establish that our earlier edition preview belongs here.
  if (!scan.complete || scan.covers.size() > kPictureProbes)
    return nullptr;
  std::shared_ptr<const EditionArt> art;
  { std::lock_guard<std::mutex> lock(cacheLock); art = cached; }
  if (!art || art->folder != folder || art->device != device || art->inode != inode ||
      art->stamps.size() != scan.audio.size() ||
      (scan.audio.size() > kPictureProbes && art->embeddedCoverCandidate)) return nullptr;
  auto image = DecodeCover(art->bytes, control);
  if (!image) return nullptr;
  std::vector<MusicSource> sources;

  for (const auto &item : scan.audio) {
    control.Check();
    auto saved = art->stamps.find(item.path.string());
    if (saved == art->stamps.end() || saved->second != MusicFileStamp(item.file) || !Unchanged(item))
      return nullptr;
    sources.push_back({saved->first, saved->second});
  }
  for (const auto &dir : scan.directories)
    if (!Unchanged(dir)) return nullptr;
  if (!Unchanged({folder, original, 0}) || !MusicSourcesUseRelease(sources, art->release))
    return nullptr;
  root.Verify("peek folder");
  fromEdition = true;
  return image;
}
}
