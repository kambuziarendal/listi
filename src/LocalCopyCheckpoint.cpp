// SPDX-License-Identifier: MIT
#include "LocalCopyCheckpoint.h"
#include "FileRevisionKey.h"
#include "Sha256.h"
#include <algorithm>
#include <array>
#include <cerrno>
#include <stdexcept>
#include <system_error>
#include <unistd.h>

namespace Listi {
namespace {
void Fail(const char *operation) {
  throw std::system_error(errno, std::generic_category(), operation);
}
struct stat Regular(int fd) {
  struct stat st{};
  if (fstat(fd, &st)) Fail("stat");
  if (!S_ISREG(st.st_mode)) throw std::runtime_error("Expected a regular file.");
  return st;
}
void Unchanged(int fd, const struct stat &before) {
  if (FileRevisionKey(Regular(fd)) != FileRevisionKey(before))
    throw std::runtime_error("File changed during verification.");
}
void PrivatePart(const struct stat &source, const struct stat &part) {
  if (part.st_nlink != 1 || part.st_uid != geteuid() || (part.st_mode & 077) ||
      (source.st_dev == part.st_dev && source.st_ino == part.st_ino))
    throw std::runtime_error("Expected a separate private copy part.");
}
// A negative output descriptor means verification only. All writes use the
// same absolute offset as the source, including short-write retries.
std::string Stream(int input, int output, off_t begin, off_t end, uint64_t &bytes) {
  Sha256 hash;
  std::array<unsigned char, 65536> buffer;
  while (begin < end) {
    const size_t want = std::min<off_t>(end - begin, buffer.size());
    const ssize_t n = pread(input, buffer.data(), want, begin);
    if (n < 0 && errno == EINTR) continue;
    if (n < 0) Fail("read");
    if (!n) throw std::runtime_error("Unexpected end of file.");
    hash.Update(buffer.data(), n);
    if (output >= 0) {
      ssize_t written = 0;
      while (written < n) {
        const auto count = pwrite(output, buffer.data() + written, n - written, begin + written);
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) Fail("write");
        if (!count) throw std::runtime_error("Empty write.");
        written += count;
      }
    }
    begin += n;
    bytes += n;
  }
  return hash.Finish();
}
std::string Ticket(const struct stat &src, const struct stat &part, const std::string &digest) {
  return "v1/" + FileRevisionKey(src) + "/" + FileRevisionKey(part) + "/" + digest;
}
}

std::string WriteCopyCheckpoint(int source, int part, off_t offset) {
  const auto src = Regular(source), start = Regular(part);
  PrivatePart(src, start);
  if (start.st_size || offset <= 0 || offset >= src.st_size)
    throw std::runtime_error("Expected an empty part and an offset inside the source.");
  uint64_t ignored = 0;
  const auto digest = Stream(source, part, 0, offset, ignored);
  if (fsync(part)) Fail("flush checkpoint");
  const auto saved = Regular(part);
  if (saved.st_size != offset || Stream(part, -1, 0, offset, ignored) != digest)
    throw std::runtime_error("Checkpoint readback failed.");
  Unchanged(source, src);
  Unchanged(part, saved);
  return Ticket(src, saved, digest);
}

ResumeCounts FinishCopyCheckpoint(int source, int part, const std::string &ticket) {
  const auto src = Regular(source), saved = Regular(part);
  PrivatePart(src, saved);
  const auto offset = saved.st_size;
  if (offset <= 0 || offset >= src.st_size) throw std::runtime_error("Invalid part length.");
  ResumeCounts counts;
  const auto prefix = Stream(part, -1, 0, offset, counts.verificationBytes);
  if (Ticket(src, saved, prefix) != ticket ||
      Stream(source, -1, 0, offset, counts.verificationBytes) != prefix)
    throw std::runtime_error("Source or copy part does not match the checkpoint.");
  Unchanged(source, src);
  Unchanged(part, saved);
  Stream(source, part, offset, src.st_size, counts.payloadBytes);
  if (fsync(part)) Fail("flush finished copy");
  const auto finished = Regular(part);
  if (finished.st_size != src.st_size ||
      Stream(source, -1, 0, src.st_size, counts.verificationBytes) !=
      Stream(part, -1, 0, src.st_size, counts.verificationBytes))
    throw std::runtime_error("Finished copy does not match the source.");
  Unchanged(source, src);
  Unchanged(part, finished);
  return counts;
}
}
