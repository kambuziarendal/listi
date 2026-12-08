// SPDX-License-Identifier: MIT
#include "RecoveryInventory.h"
#include "FileRevisionKey.h"
#include "MessageStore.h"
#include "MountedVolumeScope.h"
#include "Sha256.h"
#include "StagingSpace.h"
#include <FindDirectory.h>
#include <Path.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <stdexcept>
#include <sys/file.h>
#include <unistd.h>
#include <vector>

namespace Listi {
namespace fs = std::filesystem;
namespace {
constexpr uint32 kRecovery = 'rcvr';
constexpr size_t kReviewLimit = 16;
bool Same(const struct stat &a, const struct stat &b) {
  return a.st_dev == b.st_dev && a.st_ino == b.st_ino;
}
std::string Directory(const std::string &override, bool create) {
  std::string directory = override;
  if (directory.empty()) {
    BPath path;
    if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK ||
        path.Append("Listi-recovery") != B_OK)
      throw std::runtime_error("Cannot locate Listi recovery settings.");
    directory = path.Path();
  }
  if (create) {
    if (mkdir(directory.c_str(), 0700) == 0) {
      const int parent = open(fs::path(directory).parent_path().c_str(),
                              O_RDONLY | O_DIRECTORY);
      if (parent < 0)
        throw std::runtime_error("Cannot open the recovery inventory parent.");
      const bool synced = fsync(parent) == 0;
      close(parent);
      if (!synced)
        throw std::runtime_error("Cannot sync the recovery inventory parent.");
    } else if (errno != EEXIST) {
      throw std::runtime_error("Cannot create private Listi recovery inventory.");
    }
  }
  struct stat st;
  if (lstat(directory.c_str(), &st)) {
    if (!create && errno == ENOENT)
      return {};
    throw std::runtime_error("Cannot inspect Listi recovery inventory.");
  }
  if (!S_ISDIR(st.st_mode) || (st.st_mode & 0077) || st.st_uid != geteuid())
    throw std::runtime_error("Listi recovery inventory is not a private directory.");
  return directory;
}
std::string Printable(const std::string &path) {
  std::string out;
  for (unsigned char byte : path) {
    if (byte < ' ' || byte == 127)
      out += '?';
    else
      out += char(byte);
  }
  return out;
}
void Field(status_t status) {
  if (status != B_OK)
    throw std::runtime_error("Cannot prepare Listi recovery record.");
}
void Identify(BMessage &message, const struct stat &expected) {
  Field(message.SetInt64("device", expected.st_dev));
  Field(message.SetInt64("node", expected.st_ino));
  Field(message.SetInt64("created", expected.st_crtime));
}
void IdentifyParent(BMessage &message, const std::string &entry) {
  struct stat st;
  if (stat(fs::path(entry).parent_path().c_str(), &st))
    throw std::runtime_error("Cannot identify the recovery entry's parent.");
  Field(message.SetInt64("parent_device", st.st_dev));
  Field(message.SetInt64("parent_node", st.st_ino));
}
bool MatchesStage(const BMessage &message, const struct stat &st) {
  return int64(st.st_dev) == message.GetInt64("device", -1) &&
      int64(st.st_ino) == message.GetInt64("node", -1) &&
      int64(st.st_crtime) == message.GetInt64("created", -1);
}
bool MatchesParent(const BMessage &message, const struct stat &st) {
  return int64(st.st_dev) == message.GetInt64("parent_device", -1) &&
      int64(st.st_ino) == message.GetInt64("parent_node", -1);
}

// An interrupted planned copy is never a resumable part. Its immutable base
// names both paths; old readers see "Unknown stage; inspect manually." Each
// append binds one transition to the complete preceding record by SHA-256.
// No descriptor write, including one within a sector, is assumed atomic.
constexpr size_t kPhaseBytes = 1 + 3 * 8;
constexpr size_t kStampBytes = kPhaseBytes + 64;
using PhaseStamp = std::array<char, kStampBytes>;
std::string Digest(const char *bytes, size_t size, const std::string &previous = {}) {
  Sha256 hash;
  hash.Update(previous.data(), previous.size());
  hash.Update(bytes, size);
  return hash.Finish();
}
void EncodeNumber(char *bytes, uint64_t number) {
  for (size_t i = 0; i < 8; ++i)
    bytes[i] = static_cast<char>(number >> (8 * i));
}
uint64_t DecodeNumber(const char *bytes) {
  uint64_t number = 0;
  for (size_t i = 0; i < 8; ++i)
    number |= uint64_t(static_cast<unsigned char>(bytes[i])) << (8 * i);
  return number;
}
struct JournalFd {
  int fd;
  ~JournalFd() { if (fd >= 0) close(fd); }
  void Finish() {
    const int result = close(fd);
    fd = -1;
    if (result) throw std::runtime_error("Cannot finish planned-copy journal.");
  }
};
void WriteJournalBytes(int fd, const char *bytes, size_t size) {
  size_t at = 0;
  while (at < size) {
    const auto n = WriteStaging(fd, bytes + at, size - at);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) throw std::runtime_error("Cannot write planned-copy journal.");
    at += n;
  }
}
// This is only for the first write to our exclusive, empty reservation. No
// transfer stage has been created. Replacing a prior valid journal in place
// would lose the previous state on a torn write and is never permitted here.
void SaveInitialPlannedHeader(JournalFd &record, const fs::path &path,
                              const struct stat &inventory, struct stat &identity,
                              const std::vector<char> &bytes) {
  const auto folder = path.parent_path(), name = path.filename();
  JournalFd parent{open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW)};
  struct stat file;
  auto matches = [&](off_t size) {
    struct stat directory, namedDirectory, namedFile;
    return parent.fd >= 0 && !fstat(parent.fd, &directory) && Same(directory, inventory) &&
        directory.st_uid == geteuid() && !(directory.st_mode & 077) &&
        !lstat(folder.c_str(), &namedDirectory) && Same(directory, namedDirectory) &&
        !fstat(record.fd, &file) && Same(file, identity) && file.st_crtime == identity.st_crtime &&
        S_ISREG(file.st_mode) && file.st_nlink == 1 && file.st_uid == geteuid() &&
        !(file.st_mode & 077) && file.st_size == size &&
        !fstatat(parent.fd, name.c_str(), &namedFile, AT_SYMLINK_NOFOLLOW) && Same(file, namedFile);
  };
  if (!matches(0))
    throw std::runtime_error("Reserved planned-copy journal changed; write refused.");
  WriteJournalBytes(record.fd, bytes.data(), bytes.size());
  if (fsync(record.fd) || !matches(bytes.size()))
    throw std::runtime_error("Cannot confirm initial planned-copy journal.");
  record.Finish();
  // The payload and name must both be durable before stage creation.
  if (fsync(parent.fd))
    throw std::runtime_error("Cannot sync planned-copy journal directory.");
  struct stat directory, named;
  if (lstat(folder.c_str(), &directory) || !Same(inventory, directory) ||
      fstatat(parent.fd, name.c_str(), &named, AT_SYMLINK_NOFOLLOW) ||
      FileRevisionKey(file) != FileRevisionKey(named))
    throw std::runtime_error("Initial planned-copy journal changed.");
  identity = named;
}
// The prefix remains an ordinary manual-only BMessage. Version-one readers
// that do not understand segments see the stable stage and plan, never an old
// file presented as the current one. Only the last verified frame is active.
constexpr int32 kRetired = 6;
constexpr size_t kSegmentSize = 256 * 1024, kFrameLimit = 32 * 1024;
constexpr size_t kDigestSize = 64;
constexpr size_t kSegmentEnd = kSegmentSize - 8 - kDigestSize;
// A confirmed slot must have room for an entire next root before reuse.
constexpr size_t kCopyRoom = 4 * (8 + kFrameLimit + kDigestSize);
using SegmentBoundary = std::array<char, 8 + kDigestSize>;
constexpr uint64_t kMovingEnd = UINT64_MAX;
enum class SegmentFormat { Growing, Fixed, Moving };
const char *SegmentKey(SegmentFormat format) {
  switch (format) {
    case SegmentFormat::Growing: return "copy_segment";
    case SegmentFormat::Fixed: return "fixed_copy_segment";
    case SegmentFormat::Moving: return "moving_copy_segment";
  }
  throw std::logic_error("Unknown copy journal format.");
}
SegmentBoundary MakeMovingEnd(size_t end, const std::string &chain) {
  SegmentBoundary boundary{};
  EncodeNumber(boundary.data(), kMovingEnd);
  std::array<char, 16> witness;
  EncodeNumber(witness.data(), kMovingEnd);
  EncodeNumber(witness.data() + 8, end);
  const auto digest = Digest(witness.data(), witness.size(), chain);
  std::copy(digest.begin(), digest.end(), boundary.begin() + 8);
  return boundary;
}
bool MatchesDamagedMovingEnd(const std::vector<char> &bytes, size_t at,
                            const std::string &chain) {
  const auto marker = MakeMovingEnd(at, chain);
  const auto available = std::min(bytes.size() - at, marker.size());
  for (size_t i = 0; i < available; ++i) {
    const auto byte = bytes[at + i];
    if (byte != 0 && byte != marker[i]) return false;
  }
  return std::all_of(bytes.data() + at + available, bytes.data() + bytes.size(),
                    [](char byte) { return byte == 0; });
}
SegmentBoundary MakeSegmentBoundary(size_t end, const std::string &chain) {
  SegmentBoundary boundary{};
  EncodeNumber(boundary.data(), end);
  const auto digest = Digest(boundary.data(), 8, chain);
  std::copy(digest.begin(), digest.end(), boundary.begin() + 8);
  return boundary;
}
std::vector<char> FlattenRecord(const BMessage &message) {
  const auto size = message.FlattenedSize();
  if (size <= 0 || size > ssize_t(kFrameLimit))
    throw std::runtime_error("Invalid copy journal frame size.");
  std::vector<char> bytes(size);
  Field(message.Flatten(bytes.data(), size));
  return bytes;
}
BMessage ReadSegment(const BMessage &anchor, const std::vector<char> &bytes, SegmentFormat format) {
  const ssize_t prefix = anchor.FlattenedSize();
  const bool bounded = format != SegmentFormat::Growing;
  if (anchor.what != kRecovery || anchor.GetInt32(SegmentKey(format), 0) != 1 ||
      !anchor.HasString("copy_plan_id") || prefix <= 0 || size_t(prefix) > bytes.size() ||
      (bounded && size_t(prefix) > kFrameLimit))
    throw std::runtime_error("Invalid copy journal anchor.");
  auto chain = Digest(bytes.data(), prefix);
  BMessage last(anchor);
  int phase = kRetired;
  size_t at = prefix;
  bool zeroSuffix = false;
  try {
    // Parse independent evidence before looking at the footer: its offset
    // may be torn and must not hide a newer item's readable frames.
    const auto end = format == SegmentFormat::Fixed ? std::min(bytes.size(), kSegmentEnd) : bytes.size();
    while (at < end) {
      const auto remaining = end - at;
      if (remaining < 8) break;
      const auto n = DecodeNumber(bytes.data() + at);
      if ((bounded && !n) || (format == SegmentFormat::Moving && n == kMovingEnd)) break;
      if (remaining < 8 + kDigestSize || !n || n > kFrameLimit || n > remaining - 8 - kDigestSize)
        throw std::runtime_error("Invalid frame size.");
      // A damaged oversized container cannot supply evidence beyond the
      // largest frame end the writer permits (room for END is mandatory).
      if (format == SegmentFormat::Moving && at + 8 + n + kDigestSize > kSegmentEnd)
        throw std::runtime_error("Copy journal frame exceeds segment capacity.");
      const char *frame = bytes.data() + at;
      const auto expected = Digest(frame, 8 + n, chain);
      if (memcmp(frame + 8 + n, expected.data(), kDigestSize)) throw std::runtime_error("Invalid frame digest.");
      auto record = DecodeMessageStore(std::vector<char>(frame + 8, frame + 8 + n));
      const auto next = record.GetInt32("phase", -1);
      const bool follows = (phase == kRetired && next == int(RecoveryPhase::Intent)) ||
          (phase == int(RecoveryPhase::Intent) && next == int(RecoveryPhase::Writing)) ||
          (phase == int(RecoveryPhase::Writing) && next == int(RecoveryPhase::Publishing)) ||
          (phase == int(RecoveryPhase::Publishing) && next == kRetired);
      if (!follows || record.what != kRecovery || record.FlattenedSize() != ssize_t(n) ||
          std::string(record.GetString("kind", "")) != "copy" ||
          strcmp(record.GetString("path", ""), anchor.GetString("path", "")) ||
          strcmp(record.GetString("copy_plan_id", ""), anchor.GetString("copy_plan_id", "")) ||
          !record.HasString("source") || !record.HasString("destination") ||
          (phase != kRetired && (strcmp(record.GetString("source", ""), last.GetString("source", "")) ||
                                strcmp(record.GetString("destination", ""), last.GetString("destination", "")))))
        throw std::runtime_error("Invalid copy journal transition.");
      phase = next;
      last = record;
      chain = expected;
      at += 8 + n + kDigestSize;
    }
    if (format == SegmentFormat::Growing && at != end) throw std::runtime_error("Short frame.");
    if (format == SegmentFormat::Fixed) {
      zeroSuffix = std::all_of(bytes.data() + at, bytes.data() + end, [](char byte) { return byte == 0; });
      const auto boundary = MakeSegmentBoundary(at, chain);
      if (!zeroSuffix || bytes.size() != kSegmentSize ||
          memcmp(bytes.data() + kSegmentEnd, boundary.data(), boundary.size()))
        throw std::runtime_error("Damaged copy journal boundary or suffix.");
    }
    if (format == SegmentFormat::Moving) {
      const auto remaining = end - at;
      const auto marker = MakeMovingEnd(at, chain);
      const bool hasMarker = remaining >= 8 && DecodeNumber(bytes.data() + at) == kMovingEnd;
      const size_t padding = hasMarker ? at + std::min(remaining, marker.size()) : at;
      zeroSuffix = std::all_of(bytes.data() + padding, bytes.data() + end, [](char byte) { return byte == 0; });
      if (!zeroSuffix || !hasMarker || bytes.size() != kSegmentSize || remaining < marker.size() ||
          memcmp(bytes.data() + at, marker.data(), marker.size()))
        throw std::runtime_error("Damaged copy journal marker or suffix.");
    }
  } catch (const std::runtime_error &) {
    // Footer-only damage leaves the last complete retirement as evidence,
    // not confirmation. A possible next intent has no trustworthy names.
    const bool historical = format == SegmentFormat::Moving && phase == kRetired &&
        at != size_t(prefix) && MatchesDamagedMovingEnd(bytes, at, chain);
    if (phase == kRetired && !historical && (format == SegmentFormat::Moving || !zeroSuffix))
      last = anchor;
    Field(last.SetInt32("phase", int(RecoveryPhase::Publishing)));
    Field(last.SetString("outcome", historical
        ? "Damaged job journal; previous item's retirement frame is historical evidence only. Inspect stage and copy plan"
        : "Damaged job journal; last readable evidence only. Inspect stage and copy plan"));
    return last;
  }
  if (phase == kRetired) {
    if (at == size_t(prefix)) {
      Field(last.SetString("outcome", "No file intent recorded; consult copy plan. Manual review only"));
    } else {
      // This proves physical cleanup, not that the later plan receipt made
      // it to disk. Preserve both actual paths across that crash window.
      Field(last.SetBool("segment_cleared", true));
    }
  }
  return last;
}
BMessage ReadRecovery(const fs::path &path) {
  const auto bytes = ReadMessageStoreBytes(path.string(), true);
  BMessage base = DecodeMessageStore(bytes);
  for (const auto format : {SegmentFormat::Moving, SegmentFormat::Fixed, SegmentFormat::Growing}) {
    if (base.HasInt32(SegmentKey(format))) return ReadSegment(base, bytes, format);
  }
  if (!base.HasInt32("planned_log")) return base;
  if (base.what != kRecovery || base.GetInt32("planned_log", 0) != 1 ||
      !base.HasString("copy_plan_id") || std::string(base.GetString("kind", "")) != "copy")
    throw std::runtime_error("Invalid planned-copy journal.");
  const ssize_t baseSize = base.FlattenedSize();
  if (baseSize <= 0 || size_t(baseSize) > bytes.size())
    throw std::runtime_error("Invalid planned-copy journal header.");
  const size_t tail = bytes.size() - baseSize;
  auto digest = Digest(bytes.data(), baseSize);
  BMessage result(base);
  Field(result.SetInt32("phase", int(RecoveryPhase::Intent)));
  const RecoveryPhase steps[] = {RecoveryPhase::Writing, RecoveryPhase::Publishing, RecoveryPhase::Published};
  for (size_t offset = 0; offset < tail; offset += kStampBytes) {
    const char *stamp = bytes.data() + baseSize + offset;
    const size_t step = offset / kStampBytes;
    bool valid = step < 3 && tail - offset >= kStampBytes && stamp[0] == int(steps[step]);
    if (valid) {
      digest = Digest(stamp, kPhaseBytes, digest);
      valid = digest.compare(0, digest.size(), stamp + kPhaseBytes, digest.size()) == 0;
    }
    if (!valid) {
      // Never interpret an incomplete or damaged suffix as "not published".
      Field(base.SetInt32("phase", int(RecoveryPhase::Publishing)));
      Field(base.SetString("outcome", "Incomplete or damaged phase record; inspect both names"));
      return base;
    }
    Field(result.SetInt32("phase", int(steps[step])));
    Field(result.SetInt64("device", DecodeNumber(stamp + 1)));
    Field(result.SetInt64("node", DecodeNumber(stamp + 9)));
    Field(result.SetInt64("created", DecodeNumber(stamp + 17)));
  }
  return result;
}

bool ScanPartial(const BMessage &message, const fs::path &record, PartialCopyReview &copy) {
  if (message.GetInt64("checkpoint_offset", 0) <= 0 ||
      message.GetInt32("phase", -1) != int(RecoveryPhase::Writing) ||
      message.HasString("copy_plan_id") || message.HasInt64("original_device"))
    return false;
  copy.source = message.GetString("source", "");
  copy.stage = message.GetString("path", "");
  copy.destination = message.GetString("destination", "");
  copy.checkpoint = {message.GetString("checkpoint_source", ""),
                     message.GetString("checkpoint_digest", ""),
                     message.GetString("checkpoint_full_digest", ""),
                     message.GetInt64("checkpoint_offset", 0)};
  const auto stage = fs::path(copy.stage), destination = fs::path(copy.destination);
  const auto target = destination.filename().string();
  const auto expectedStage = ".listi-copy-" + record.filename().string().substr(7) + ".tmp";
  if (copy.source.empty() || copy.source.front() != '/' || target.empty() ||
      target == "." || target == ".." || copy.source == copy.destination ||
      !destination.is_absolute() || destination == stage || copy.source == copy.stage ||
      stage.filename() != expectedStage || stage.parent_path() != destination.parent_path())
    return false;
  if (copy.checkpoint.prefixDigest.size() != 64 || copy.checkpoint.sourceDigest.size() != 64 ||
      lstat(copy.source.c_str(), &copy.sourceIdentity) || !S_ISREG(copy.sourceIdentity.st_mode) ||
      FileRevisionKey(copy.sourceIdentity) != copy.checkpoint.sourceRevision ||
      lstat(stage.parent_path().c_str(), &copy.parentIdentity) || !S_ISDIR(copy.parentIdentity.st_mode) ||
      !MatchesParent(message, copy.parentIdentity))
    return false;
  struct stat existing;
  if (!lstat(copy.destination.c_str(), &existing) || errno != ENOENT)
    return false;
  const int fd = open(copy.stage.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
  if (fd < 0) return false;
  const auto &st = copy.stageIdentity;
  const bool eligible = !fstat(fd, &copy.stageIdentity) && S_ISREG(st.st_mode) &&
      st.st_uid == geteuid() && !(st.st_mode & 077) && st.st_nlink == 1 &&
      MatchesStage(message, st) && st.st_dev == copy.parentIdentity.st_dev &&
      st.st_size >= copy.checkpoint.offset && st.st_size <= copy.sourceIdentity.st_size &&
      flock(fd, LOCK_EX | LOCK_NB) == 0;
  const auto space = eligible ? ReadStagingSpace(fd) : std::nullopt;
  close(fd);
  if (!eligible) return false;
  copy.space = EstimatePartialResumeSpace(copy.sourceIdentity.st_size, st.st_size, space);
  copy.record = record.string();
  copy.stageRevision = FileRevisionKey(st);
  return true;
}
void UnlinkRecord(const std::string &path, const struct stat &identity,
                  const struct stat &inventoryIdentity, bool requireRevision = false);
} // namespace

RecoveryRecord::~RecoveryRecord() = default;

RecoveryRecord::RecoveryRecord(const PartialCopyReview &copy)
    : message(std::make_unique<BMessage>()), path(copy.record), stage(copy.stage),
      phase(RecoveryPhase::Writing) {}

void RecoveryRecord::ConfirmCopyCheckpoint(const PartialCopyReview &copy) {
  const auto record = fs::path(path);
  const auto directory = Directory(record.parent_path().string(), false);
  if (directory.empty() || lstat(directory.c_str(), &inventoryIdentity) ||
      lstat(path.c_str(), &identity) || !S_ISREG(identity.st_mode) ||
      FileRevisionKey(identity) != copy.recordRevision)
    throw std::runtime_error("Recovery record changed since review. Check local paths again.");
  *message = LoadMessageStore(path, true);
  struct stat after;
  if (message->what != kRecovery || lstat(path.c_str(), &after) ||
      FileRevisionKey(after) != copy.recordRevision ||
      message->GetInt32("phase", -1) != int(RecoveryPhase::Writing) ||
      std::string(message->GetString("kind", "")) != "copy" ||
      message->GetString("source", "") != copy.source ||
      message->GetString("path", "") != copy.stage ||
      message->GetString("destination", "") != copy.destination ||
      message->GetInt64("checkpoint_offset", 0) != copy.checkpoint.offset ||
      message->GetString("checkpoint_source", "") != copy.checkpoint.sourceRevision ||
      message->GetString("checkpoint_digest", "") != copy.checkpoint.prefixDigest ||
      message->GetString("checkpoint_full_digest", "") != copy.checkpoint.sourceDigest)
    throw std::runtime_error("Recovery record changed since review. Check local paths again.");
}

void RecoveryRecord::SaveCopyCheckpoint(const CopyCheckpointWitness &checkpoint) {
  if (phase != RecoveryPhase::Writing || std::string(message->GetString("kind", "")) != "copy")
    throw std::logic_error("Cannot checkpoint a copy outside its writing phase.");
  Field(message->SetInt64("checkpoint_offset", checkpoint.offset));
  Field(message->SetString("checkpoint_source", checkpoint.sourceRevision.c_str()));
  Field(message->SetString("checkpoint_digest", checkpoint.prefixDigest.c_str()));
  Field(message->SetString("checkpoint_full_digest", checkpoint.sourceDigest.c_str()));
  Save();
}

int RecoveryRecord::Reserve(const std::string &directory, bool keepDescriptor) {
  if (lstat(directory.c_str(), &inventoryIdentity) || !S_ISDIR(inventoryIdentity.st_mode) ||
      (inventoryIdentity.st_mode & 0077) || inventoryIdentity.st_uid != geteuid())
    throw std::runtime_error("Listi recovery inventory changed.");
  path = directory + "/record-XXXXXX";
  const int fd = mkstemp(path.data());
  if (fd < 0)
    throw std::runtime_error("Cannot reserve a Listi recovery record.");
  const bool known = !fstat(fd, &identity);
  if (known && keepDescriptor) return fd;
  if (close(fd) || !known)
    throw std::runtime_error("Cannot identify a reserved recovery record.");
  return -1;
}

void RecoveryRecord::Save() {
  SaveMessageStore(path, *message, &identity, &identity, &inventoryIdentity);
}

RecoveryRecord::RecoveryRecord(const std::string &kind, const std::string &entry,
                               const struct stat &expected,
                               const std::string &inventory)
    : message(std::make_unique<BMessage>(kRecovery)), stage(entry) {
  Field(message->AddString("kind", kind.c_str()));
  Field(message->AddString("path", entry.c_str()));
  Identify(*message, expected);
  IdentifyParent(*message, entry);
  Reserve(Directory(inventory, true));
  try { Save(); }
  catch (...) { Retire(); throw; }
}

RecoveryRecord::RecoveryRecord(const std::string &kind, const std::string &folder,
                               const std::string &prefix, const std::string &source,
                               const std::string &destination, const std::string &inventory,
                               const std::string &copyPlanId, CopyJournalSlot *reuse)
    : slot(reuse), message(std::make_unique<BMessage>(kRecovery)) {
  const bool plannedCopy = kind == "copy" && !copyPlanId.empty();
  if (slot && !plannedCopy) throw std::logic_error("Only planned copies can share a journal slot.");
  if (slot && slot->idle && !slot->idle->confirmed)
    slot->idle.reset(); // Detached evidence is not ours to delete or reuse.
  if (slot && slot->idle) {
    const auto &idle = *slot->idle;
    const auto limit = idle.fixed ? kSegmentEnd - kCopyRoom : kSegmentSize;
    if (idle.size > off_t(limit) || fs::path(idle.stage).parent_path() != fs::path(folder))
      slot->Close();
  }
  JournalFd reservation{-1};
  if (slot && slot->idle) {
    const auto &idle = *slot->idle;
    path = idle.path;
    inventoryIdentity = idle.inventory;
    identity = idle.record;
    logDigest = idle.digest;
    logSize = idle.size;
    fixedSegment = idle.fixed;
    slot->idle.reset();
  } else {
    reservation.fd = Reserve(Directory(inventory, true), plannedCopy);
  }
  const auto id = path.substr(path.rfind('-') + 1);
  stage = folder + (folder.back() == '/' ? "" : "/") + prefix + id;
  if (kind == "upload") {
    stage += ".part";
  } else {
    // Haiku FAT rejects a leading-dot filename without an extension.
    if (kind == "copy")
      stage += ".tmp";
    IdentifyParent(*message, stage);
  }
  Field(message->AddString("kind", kind.c_str()));
  Field(message->AddString("path", stage.c_str()));
  Field(message->AddString("source", source.c_str()));
  Field(message->AddString("destination", destination.c_str()));
  if (!copyPlanId.empty()) Field(message->AddString("copy_plan_id", copyPlanId.c_str()));
  Field(message->AddInt32("phase", static_cast<int32>(phase)));
  if (kind == "copy") {
    struct stat st;
    if (!lstat(source.c_str(), &st)) {
      Field(message->AddInt64("source_device", st.st_dev));
      Field(message->AddInt64("source_node", st.st_ino));
    }
    if (!lstat(destination.c_str(), &st)) {
      Field(message->AddInt64("original_device", st.st_dev));
      Field(message->AddInt64("original_node", st.st_ino));
    }
  }
  try {
    if (slot) {
      if (reservation.fd >= 0) {
        fs_info volume;
        fixedSegment = fs_stat_dev(identity.st_dev, &volume) == 0 && IsFixedLocalBfs(volume) &&
            StagingSpaceAvailable(reservation.fd, kSegmentSize + kFrameLimit + 8 + kDigestSize +
                                                  sizeof(SegmentBoundary));
        BMessage anchor(kRecovery);
        Field(anchor.AddInt32(SegmentKey(fixedSegment ? SegmentFormat::Moving : SegmentFormat::Growing), 1));
        Field(anchor.AddString("kind", "copy"));
        Field(anchor.AddString("path", stage.c_str()));
        Field(anchor.AddString("copy_plan_id", copyPlanId.c_str()));
        Field(anchor.AddString("source", ("See copy plan " + copyPlanId).c_str()));
        Field(anchor.AddString("destination", folder.c_str()));
        Field(anchor.AddString("outcome", "Job journal; inspect with a segment-aware Listi before acting"));
        Field(anchor.AddInt32("phase", 5));
        auto bytes = FlattenRecord(anchor);
        logSize = bytes.size();
        logDigest = Digest(bytes.data(), bytes.size());
        if (fixedSegment) {
          const auto marker = MakeMovingEnd(logSize, logDigest);
          bytes.resize(kSegmentSize, 0);
          std::copy(marker.begin(), marker.end(), bytes.begin() + logSize);
          // Allocate the complete backing once, before any stage exists. Do
          // not truncate, seek past EOF or depend on filesystem preallocation.
        }
        SaveInitialPlannedHeader(reservation, path, inventoryIdentity, identity, bytes);
      }
      AppendSegmentFrame();
    } else if (plannedCopy) {
      BMessage header(*message);
      Field(header.SetInt32("planned_log", 1));
      Field(header.SetInt32("phase", 5)); // Unknown to older readers.
      const ssize_t size = header.FlattenedSize();
      if (size <= 0 || size > 1024 * 1024 - ssize_t(3 * kStampBytes))
        throw std::runtime_error("Invalid planned-copy header size.");
      std::vector<char> bytes(size);
      Field(header.Flatten(bytes.data(), size));
      logDigest = Digest(bytes.data(), bytes.size());
      SaveInitialPlannedHeader(reservation, path, inventoryIdentity, identity, bytes);
      logSize = size;
    } else {
      Save();
    }
  } catch (...) {
    // No stage creation follows a refused intent. Preserve torn or replaced
    // segments for independent inspection rather than truncating their prefix.
    if (!slot) Retire();
    else if (reservation.fd >= 0) {
      // A refusal before any write (such as ENOSPC) should not leave a bogus
      // review entry. Only remove the unchanged exclusive empty reservation.
      try { UnlinkRecord(path, identity, inventoryIdentity, true); }
      catch (...) {}
    }
    throw;
  }
}

void RecoveryRecord::Advance(RecoveryPhase next, const struct stat *bound) {
  if (int(next) != int(phase) + 1)
    throw std::logic_error("Invalid Listi recovery transition.");
  if (bound)
    Identify(*message, *bound);
  SavePhase(next);
}

void RecoveryRecord::PrepareCopyPublication() {
  if (phase != RecoveryPhase::Writing || std::string(message->GetString("kind", "")) != "copy")
    throw std::logic_error("Invalid Listi copy publication transition.");
  // No namespace operation separates Ready from Publishing in a local copy.
  // Until this save succeeds the durable Writing state still excludes rename.
  SavePhase(RecoveryPhase::Publishing);
}

void RecoveryRecord::AppendPlannedPhase(RecoveryPhase next) {
  PhaseStamp stamp{};
  stamp[0] = static_cast<char>(next);
  EncodeNumber(stamp.data() + 1, message->GetInt64("device", -1));
  EncodeNumber(stamp.data() + 9, message->GetInt64("node", -1));
  EncodeNumber(stamp.data() + 17, message->GetInt64("created", -1));
  const auto digest = Digest(stamp.data(), kPhaseBytes, logDigest);
  std::copy(digest.begin(), digest.end(), stamp.begin() + kPhaseBytes);

  AppendChecked(std::vector<char>(stamp.begin(), stamp.end()), digest);
}

void RecoveryRecord::AppendSegmentFrame() {
  const auto bytes = FlattenRecord(*message);
  std::vector<char> frame(8 + bytes.size());
  EncodeNumber(frame.data(), bytes.size());
  std::copy(bytes.begin(), bytes.end(), frame.begin() + 8);
  const auto digest = Digest(frame.data(), frame.size(), logDigest);
  frame.insert(frame.end(), digest.begin(), digest.end());
  AppendChecked(std::move(frame), digest);
}

void RecoveryRecord::AppendChecked(std::vector<char> bytes, const std::string &digest) {
  const auto folder = fs::path(path).parent_path();
  const off_t before = logSize;
  // If any validation or flush fails, keep the evidence, including a torn
  // tail. Never append behind it or replace a concurrently tampered record.
  logSize = -1;
  if (before <= 0 || (fixedSegment && (before > off_t(kSegmentEnd) ||
                              bytes.size() > kSegmentEnd - size_t(before))))
    throw std::runtime_error("Invalid planned-copy journal offset.");
  const off_t next = before + bytes.size();
  if (fixedSegment) {
    // One contiguous write replaces the old marker with a frame and its
    // successor marker. The reader validates torn writes independently.
    const auto marker = MakeMovingEnd(next, digest);
    bytes.insert(bytes.end(), marker.begin(), marker.end());
  }
  struct stat node;
  auto current = [&](int fd, off_t size) {
    struct stat named, directory;
    return !fstat(fd, &node) && S_ISREG(node.st_mode) && node.st_nlink == 1 &&
        node.st_uid == geteuid() && !(node.st_mode & 077) && node.st_size == size &&
        Same(identity, node) && identity.st_crtime == node.st_crtime &&
        !lstat(path.c_str(), &named) && Same(named, node) &&
        !lstat(folder.c_str(), &directory) && Same(directory, inventoryIdentity) &&
        S_ISDIR(directory.st_mode) && directory.st_uid == geteuid() && !(directory.st_mode & 077);
  };
  const int mode = O_WRONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK;
  const int fd = open(path.c_str(), fixedSegment ? mode : mode | O_APPEND);
  if (fd < 0) throw std::runtime_error("Cannot open planned-copy journal.");
  try {
    if (!current(fd, fixedSegment ? off_t(kSegmentSize) : before) ||
        FileRevisionKey(identity) != FileRevisionKey(node))
      throw std::runtime_error("Planned-copy journal changed; write refused.");
    if (fixedSegment && lseek(fd, before, SEEK_SET) != before)
      throw std::runtime_error("Cannot position planned-copy journal.");
    WriteJournalBytes(fd, bytes.data(), bytes.size());
    if (fsync(fd) || !current(fd, fixedSegment ? off_t(kSegmentSize) : next))
      throw std::runtime_error("Cannot confirm planned-copy journal update.");
  } catch (...) {
    close(fd);
    throw;
  }
  if (close(fd)) throw std::runtime_error("Cannot finish planned-copy journal update.");
  identity = node;
  logSize = next;
  logDigest = digest;
}

void RecoveryRecord::SavePhase(RecoveryPhase next) {
  Field(message->SetInt32("phase", static_cast<int32>(next)));
  if (slot) AppendSegmentFrame();
  else if (logSize) AppendPlannedPhase(next);
  else Save();
  phase = next;
}

void RecoveryRecord::NoteFailure(bool cancelled) noexcept {
  if (slot) {
    // This item cannot donate an idle slot. A successful replacement below
    // leaves a plain legacy-readable record for this one exact failed item.
    slot->idle.reset();
    slot = nullptr;
  }
  if (logSize < 0) return;
  try {
    Field(message->SetInt32("phase", int(phase)));
    Field(message->SetString("outcome", cancelled ? "Cancelled" : "Failed or interrupted"));
    Save();
    logSize = 0;
  } catch (...) {
    // The last synced phase is still sufficient for conservative review.
  }
}

namespace {
void UnlinkRecord(const std::string &path, const struct stat &identity,
                  const struct stat &inventoryIdentity, bool requireRevision) {
  const auto record = fs::path(path);
  const int parent = open(record.parent_path().c_str(),
                          O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
  if (parent < 0)
    throw std::runtime_error("Cannot open the Listi recovery inventory.");
  struct stat now;
  const auto leaf = record.filename();
  const bool removed =
      !fstat(parent, &now) && Same(inventoryIdentity, now) &&
      !fstatat(parent, leaf.c_str(), &now, AT_SYMLINK_NOFOLLOW) &&
      Same(identity, now) && (!requireRevision || (S_ISREG(now.st_mode) && now.st_nlink == 1 &&
          now.st_uid == geteuid() && !(now.st_mode & 077) && now.st_crtime == identity.st_crtime &&
          FileRevisionKey(now) == FileRevisionKey(identity))) && !unlinkat(parent, leaf.c_str(), 0) && !fsync(parent);
  close(parent);
  if (!removed)
    throw std::runtime_error("Could not confirm removal of the Listi recovery record.");
}

}
bool CopyJournalSlot::AwaitingReceipt(const std::string &source) const {
  return idle && !idle->confirmed && idle->source == source;
}
void CopyJournalSlot::ConfirmReceipt(const std::string &source) {
  if (!AwaitingReceipt(source)) throw std::logic_error("Wrong retired copy journal slot.");
  idle->confirmed = true;
}
void CopyJournalSlot::Close() {
  if (!idle) return;
  auto retired = std::move(*idle);
  idle.reset();
  if (retired.confirmed) UnlinkRecord(retired.path, retired.record, retired.inventory, true);
}
void RecoveryRecord::Retire() {
  if (logSize < 0) throw std::runtime_error("Unconfirmed planned-copy journal retained for review.");
  if (!slot) {
    UnlinkRecord(path, identity, inventoryIdentity);
    return;
  }
  if (phase != RecoveryPhase::Publishing) throw std::logic_error("Unpublished job journal cannot be reused.");
  Field(message->SetInt32("phase", kRetired));
  AppendSegmentFrame();
  slot->idle = CopyJournalSlot::Idle{path, stage, logDigest, message->GetString("source", ""),
                                     identity, inventoryIdentity, logSize, fixedSegment};
}

std::string ReviewRecovery(const std::string &inventory, RecoveryReview mode,
                           const std::atomic<bool> *closed, std::optional<PartialCopyReview> *partial) {
  auto cancelled = [&] { return closed && closed->load(); };
  const auto directory = Directory(inventory, false);
  if (partial) partial->reset();
  if (directory.empty())
    return "No pending recovery records.";
  std::vector<std::pair<fs::file_time_type, fs::path>> records;
  for (const auto &record : fs::directory_iterator(directory)) {
    if (cancelled())
      return {};
    const auto name = record.path().filename().string();
    if (name.size() != 13 || name.rfind("record-", 0) != 0 ||
        !fs::is_regular_file(record.symlink_status()))
      continue;
    std::error_code error;
    const auto stamp = record.last_write_time(error);
    records.emplace_back(error ? fs::file_time_type::min() : stamp, record.path());
  }
  std::sort(records.rbegin(), records.rend());
  std::string review;
  for (size_t i = 0; i < std::min(kReviewLimit, records.size()); ++i) {
    if (cancelled())
      return {};
    const auto &record = records[i].second;
    try {
      struct stat opened;
      if (lstat(record.c_str(), &opened) || !S_ISREG(opened.st_mode))
        throw std::runtime_error("Invalid recovery record.");
      const auto message = ReadRecovery(record);
      const std::string kind = message.GetString("kind", "");
      const std::string path = message.GetString("path", "");
      const bool remote = kind == "upload";
      if (message.what != kRecovery ||
          (kind != "archive" && kind != "rename" && kind != "copy" && kind != "codec" && kind != "scratch" && !remote) ||
          path.empty() || (!remote && path[0] != '/'))
        throw std::runtime_error("Invalid record.");
      const int phase = message.GetInt32("phase", -1);
      if (kind == "copy" && phase == kRetired && message.GetBool("segment_cleared", false)) {
        review += "Retired segment: stage cleanup confirmed; consult the copy plan for the delivery receipt. No replay.";
        review += "\nSource: " + Printable(message.GetString("source", ""));
        review += "\nDestination: " + Printable(message.GetString("destination", ""));
        review += "\nStage: " + Printable(path) + "\nPlan: " + Printable(message.GetString("copy_plan_id", "")) + "\n";
        continue;
      }
      review += kind == "archive" ? "Archive staging: " : kind == "rename" ?
          "Bulk rename journal: " : remote ? "Remote upload: " :
          kind == "codec" ? "Codec scratch: " : kind == "scratch" ? "Local transfer staging: " : "File copy: ";
      review += Printable(path);
      if (phase >= 0) {
        review += "\nOperation: " + Printable(record.filename()) +
                  " (" + Printable(message.GetString("outcome", "interrupted or active")) + ")";
        review += "\nSource: " + Printable(message.GetString("source", "")) +
                  "\nDestination: " + Printable(message.GetString("destination", ""));
        if ((kind == "copy" || kind == "archive") && phase >= int(RecoveryPhase::Publishing))
          review += "\nIf a previous destination was captured, inspect " + Printable(path + ".previous") +
                    " (original filename inside).";
        // Older two-rename uploads could have moved the original aside.
        if (remote && message.HasString("backup"))
          review += "\nPossible original (manual inspection): " +
                    Printable(message.GetString("backup", ""));
        const char *labels[] = {"Stage creation not confirmed; inspect manually.",
            "Writing or verifying; not published.", "Ready for publication.",
            "Uncertain publication; inspect both names.",
            "Published; cleanup or directory flush not confirmed."};
        review += "\n" + std::string(phase < 5 ? labels[phase] : "Unknown stage; inspect manually.");
      }
      if (remote) {
        review += "\nRemote ownership cannot be proved; review only.\n";
        continue;
      }
      if (mode == RecoveryReview::JournalOnly) {
        review += "\nIdentity not checked. Do not assume this path is safe to reuse.\n";
        continue;
      }
      struct stat st, parent;
      const bool matched = !cancelled() && !lstat(path.c_str(), &st) && !cancelled() &&
          !stat(fs::path(path).parent_path().c_str(), &parent) &&
          MatchesStage(message, st) && MatchesParent(message, parent);
      bool canReview = false;
      if (matched && kind == "copy" && partial && !*partial && !cancelled()) {
        PartialCopyReview candidate;
        struct stat after;
        if (ScanPartial(message, record, candidate) && !lstat(record.c_str(), &after) &&
            FileRevisionKey(after) == FileRevisionKey(opened)) {
          candidate.recordRevision = FileRevisionKey(opened);
          *partial = std::move(candidate);
          canReview = true;
        }
      }
      if (canReview)
        review += "\nRecorded identity matches. Partial copy available for review; contents not verified yet.\n";
      else
        review += matched ? "\nRecorded identity matches. Review only.\n"
                          : "\nMissing or identity changed. Do not reuse this path.\n";
    } catch (const std::exception &) {
      review += "Unreadable recovery record: " + Printable(record) + "\n";
    }
  }
  if (records.size() > kReviewLimit)
    review += "\nMore records are available in " + Printable(directory) + ".";
  return records.empty() ? "No pending recovery records." : review;
}
} // namespace Listi
