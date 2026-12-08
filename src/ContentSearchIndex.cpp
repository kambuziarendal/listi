// SPDX-License-Identifier: MIT
#include "ContentSearchIndex.h"
#include "Sha256.h"
#include <FindDirectory.h>
#include <Path.h>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace Listi {
namespace {
constexpr char magic[] = "Listi content trigram index 1";
constexpr unsigned slots = 4096;
struct Record {
  char revision[64]; // SHA-256 of path and file revision
  ContentSearchIndex::Signature signature;
  char checksum[64]; // Reject damaged or concurrently overwritten slots.
};
off_t Offset(const std::string &revision) {
  unsigned hash = 0;
  for (unsigned char c : revision)
    hash = hash * 31 + c;
  return sizeof(magic) + off_t(hash % slots) * sizeof(Record);
}
std::string Checksum(const Record &record) {
  Sha256 hash;
  hash.Update(record.revision, sizeof(record.revision));
  hash.Update(record.signature.data(), record.signature.size());
  return hash.Finish();
}
unsigned Bit(const char *s) {
  const auto *p = reinterpret_cast<const unsigned char *>(s);
  return ((p[0] * 31u + p[1]) * 31u + p[2]) % (ContentSearchIndex::Signature{}.size() * 8);
}
}
std::string ContentSearchIndex::DefaultPath() {
  BPath path;
  if (find_directory(B_USER_CACHE_DIRECTORY, &path, true) != B_OK ||
      path.Append("Listi_content_trigrams_v1") != B_OK) return {};
  return path.Path();
}
ContentSearchIndex::ContentSearchIndex(const std::string &path) {
  if (path.empty()) return;
  const int flags = O_RDWR | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK;
  int fd = open(path.c_str(), flags | O_CREAT | O_EXCL, 0600);
  const bool created = fd >= 0;
  if (!created && errno == EEXIST) fd = open(path.c_str(), flags);
  if (fd < 0) return;
  struct stat st;
  char header[sizeof(magic)];
  if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
      st.st_nlink == 1 && !(st.st_mode & 0077) &&
      st.st_size <= off_t(sizeof(magic) + slots * sizeof(Record)) &&
      (created ? pwrite(fd, magic, sizeof(magic), 0) == ssize_t(sizeof(magic))
               : pread(fd, header, sizeof(header), 0) == ssize_t(sizeof(header)) &&
                 !memcmp(header, magic, sizeof(magic)))) {
    descriptor = fd;
  } else {
    close(fd);
  }
}
ContentSearchIndex::~ContentSearchIndex() {
  if (Available()) close(descriptor);
}
std::string ContentSearchIndex::Revision(const std::string &path, const struct stat &st,
                                         Representation representation) {
  if (!S_ISREG(st.st_mode) || st.st_size < 3 || st.st_size > MaxDocument ||
      (!st.st_ctim.tv_nsec && !st.st_mtim.tv_nsec)) return {};
  int64_t fields[] = {int64_t(st.st_dev), int64_t(st.st_ino), int64_t(st.st_mode),
      st.st_size, st.st_crtim.tv_sec, st.st_crtim.tv_nsec, st.st_mtim.tv_sec,
      st.st_mtim.tv_nsec, st.st_ctim.tv_sec, st.st_ctim.tv_nsec};
  Sha256 hash;
  hash.Update(fields, sizeof(fields));
  hash.Update(path.data(), path.size());
  // A real path has no NUL. Keep legacy byte signatures intact and isolate
  // ODT signatures by the version of the paragraph extraction semantics.
  if (representation == Representation::OdtParagraphs) {
    constexpr char domain[] = "\0odt-paragraphs-v1";
    hash.Update(domain, sizeof(domain));
  }
  return hash.Finish();
}
ContentSearchIndex::Signature ContentSearchIndex::Summarize(std::string_view bytes) {
  Signature signature{};
  Include(signature, bytes);
  return signature;
}
void ContentSearchIndex::Include(Signature &signature, std::string_view bytes) {
  for (size_t i = 2; i < bytes.size(); ++i) {
    const auto bit = Bit(bytes.data() + i - 2);
    signature[bit / 8] |= 1u << (bit % 8);
  }
}
ContentSearchIndex::Lookup ContentSearchIndex::Check(const std::string &revision,
                                                      std::string_view needle) const {
  if (!Available() || revision.size() != 64 || needle.size() < 3) return Lookup::Unknown;
  Record record;
  if (pread(descriptor, &record, sizeof(record), Offset(revision)) != ssize_t(sizeof(record)) ||
      memcmp(record.revision, revision.data(), revision.size()) ||
      memcmp(record.checksum, Checksum(record).data(), sizeof(record.checksum))) return Lookup::Unknown;
  for (size_t i = 2; i < needle.size(); ++i) {
    const auto bit = Bit(needle.data() + i - 2);
    if (!(record.signature[bit / 8] & (1u << (bit % 8)))) return Lookup::Absent;
  }
  return Lookup::Possible;
}
bool ContentSearchIndex::Put(const std::string &revision, const Signature &signature) {
  if (!Available() || revision.size() != 64) return false;
  Record record;
  memcpy(record.revision, revision.data(), revision.size());
  record.signature = signature;
  const auto checksum = Checksum(record);
  memcpy(record.checksum, checksum.data(), sizeof(record.checksum));
  return pwrite(descriptor, &record, sizeof(record), Offset(revision)) == ssize_t(sizeof(record));
}
}
