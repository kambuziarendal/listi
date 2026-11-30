// SPDX-License-Identifier: MIT
#include "ArchiveJobs.h"
#include "VirtualFile.h"
#include <Application.h>
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;

namespace {
std::string destination;
std::atomic<bool> armed{false};
std::atomic<int> writes{0};

std::string Bytes(const fs::path &file) {
  std::ifstream input(file, std::ios::binary);
  if (!input)
    throw std::runtime_error("Cannot reopen " + file.string());
  return {std::istreambuf_iterator<char>(input), {}};
}

std::string Member(const std::string &url, const std::string &leaf) {
  std::string bytes;
  ReadFile(ChildLocation(url, leaf), [&](const char *data, size_t size) { bytes.append(data, size); });
  return bytes;
}
}

extern "C" ssize_t __real_write(int, const void *, size_t);
extern "C" ssize_t __wrap_write(int fd, const void *data, size_t size) {
  if (armed && size) {
    struct stat named, writer;
    if (!lstat(destination.c_str(), &named) && !fstat(fd, &writer) &&
        named.st_dev == writer.st_dev && named.st_ino == writer.st_ino) {
      const int call = ++writes;
      if (call == 1)
        return __real_write(fd, data, std::min<size_t>(3, size));
      if (call == 2) {
        errno = EIO;
        return -1;
      }
    }
  }
  return __real_write(fd, data, size);
}

int main() {
  BApplication app("application/x-vnd.Listi-archive-replacement-test");
  char temp[] = "/tmp/Listi-archive-replacement-XXXXXX";
  if (!mkdtemp(temp))
    return 2;
  const fs::path root(temp);
  int status = 0;
  try {
    const auto keep = root / "keep", remove = root / "remove", add = root / "addition";
    std::ofstream(keep) << "retained";
    std::ofstream(remove) << "original";
    std::ofstream(add) << "incoming";
    auto create = PrepareArchiveJob(false, {keep.string(), remove.string()});
    create.archiveFormat = "zip";
    SetArchiveDestination(create, root.string(), "original.zip");
    if (Run(create, {}).completed != 1)
      throw std::runtime_error("Cannot create two-member ZIP fixture");
    destination = create.destination;
    const auto original = Bytes(destination);
    auto edit = PrepareArchiveEditJob(destination, {add.string()},
                                      {ChildLocation(OpenArchive(destination), "remove")});
    // An existing in-place job (including a previously queued snapshot) must
    // never infer another filename or attempt to replace the selected archive.
    const auto refused = Run(edit, {});
    if (refused.errors.empty() || refused.completed || Bytes(destination) != original)
      throw std::runtime_error("In-place job did not fail before changing its source");
    const auto sourceArchive = destination;
    edit.archiveOutputLeaf = "changed.zip";
    destination = (root / edit.archiveOutputLeaf).string();
    armed = true;
    const auto result = Run(edit, {});
    armed = false;
    const auto url = OpenArchive(sourceArchive);
    if (result.completed || result.errors.empty() || !result.publishedArchiveVersion.empty() ||
        result.cancelled || Bytes(sourceArchive) != original || Bytes(add) != "incoming" ||
        ListFiles(url).size() != 2 || Member(url, "keep") != "retained" ||
        Member(url, "remove") != "original")
      throw std::runtime_error("Failed edit did not retain the two original members on their original path");
    if (writes != 2)
      throw std::runtime_error("Did not exercise a short write followed by EIO at the output name");
    const auto partial = Bytes(destination);
    const auto retry = Run(edit, {});
    if (partial.size() != 3 || retry.completed || retry.errors.empty() ||
        Bytes(destination) != partial || Bytes(sourceArchive) != original)
      throw std::runtime_error("Retry replaced a prior incomplete output");

    edit.archiveOutputLeaf = "retry.zip";
    const auto success = Run(edit, {});
    const auto newPath = (root / edit.archiveOutputLeaf).string();
    const auto newUrl = OpenArchive(newPath);
    if (success.completed != 1 || !success.errors.empty() ||
        success.completedRoots != std::vector<std::pair<std::string, std::string>>{{sourceArchive, newPath}} ||
        ListFiles(newUrl).size() != 2 || Member(newUrl, "keep") != "retained" ||
        Member(newUrl, "addition") != "incoming" || Bytes(sourceArchive) != original ||
        Bytes(destination) != partial)
      throw std::runtime_error("Retry under a new name did not publish exactly the edited archive");
    std::cout << "PASS failed Save As preserves both original members; retry claims only a new name" << std::endl;
  } catch (const std::exception &e) {
    armed = false;
    std::cerr << "FAIL " << e.what() << std::endl;
    status = 1;
  }
  fs::remove_all(root);
  return status;
}
