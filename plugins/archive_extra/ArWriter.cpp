// SPDX-License-Identifier: MIT
#include "ArWriter.h"
#include "ArFormat.h"
#include "ArchiveBackend.h"
#include "HostServices.h"

#include <algorithm>
#include <set>
#include <vector>

namespace Listi {
namespace {
using namespace ArFormat;

void Write(int fd, std::string_view bytes) {
  while (!bytes.empty()) {
    const auto count = HostWriteStaging(fd, bytes.data(), bytes.size());
    if (count < 0 && errno == EINTR)
      continue;
    Require(count > 0, "Cannot write Unix ar data.");
    bytes.remove_prefix(count);
  }
}

std::string Field(std::string value, size_t width) {
  Require(value.size() <= width, "A Unix ar header field does not fit.");
  value.resize(width, ' ');
  return value;
}

std::string Octal(unsigned value) {
  std::string result;
  do {
    result.insert(result.begin(), '0' + value % 8);
    value /= 8;
  } while (value);
  return result;
}

void Header(int fd, const std::string &name, uint64_t size, time_t modified,
            unsigned mode, bool table = false) {
  Write(fd, Field(name, 16) + Field(table ? "" : std::to_string(modified), 12) +
                Field(table ? "" : "0", 6) + Field(table ? "" : "0", 6) +
                Field(table ? "" : Octal(mode), 8) +
                Field(std::to_string(size), 10) + "`\n");
}

struct Source {
  std::string path, name, headerName, extraName;
  struct stat state {};
};
} // namespace

void ArCreate(int outputFd, const std::vector<std::string> &paths, bool bsd,
              const Hooks &hooks) {
  const TransferControl control{hooks.proceed, {}};
  control.Check();
  Require(paths.size() < kMaxMembers, "Unix ar has too many members.");
  std::vector<Source> sources;
  std::set<std::string> names;
  std::string table;
  for (const auto &path : paths) {
    control.Check();
    Source source;
    source.path = path;
    source.name = Leaf(path);
    const auto &name = source.name;
    Require(!name.empty() && SafeArchivePath(name.c_str()) == name &&
                name.size() <= 255 && name.find('/') == std::string::npos &&
                !SymbolIndex(name) && names.insert(name).second,
            "Unix ar requires valid, unique member names.");
    auto &state = source.state;
    Require(!lstat(path.c_str(), &state) && S_ISREG(state.st_mode) &&
                state.st_size >= 0,
            "Unix ar supports only regular files, not folders or links: " +
                path);
    Require(state.st_mtime >= 0 && uint64_t(state.st_mtime) <= 999999999999ULL,
            "Unix ar cannot store this file's modification time: " + path);
    Require(!(state.st_mode & 07000),
            "Unix ar cannot safely store special permissions: " + path);
    if (!EncodedName(name))
      source.headerName = bsd ? name : name + "/";
    else if (bsd) {
      source.extraName = name;
      // BSD extended names use NUL padding so the member starts aligned.
      source.extraName.resize((name.size() + 3) & ~size_t(3), '\0');
      source.headerName = "#1/" + std::to_string(source.extraName.size());
    } else {
      source.headerName = "/" + std::to_string(table.size());
      table += name + "/\n";
      Require(table.size() <= kMaxTableSize,
              "Unix ar name table is too large.");
    }
    Require(uint64_t(state.st_size) + source.extraName.size() <= kMaxSize,
            "Unix ar cannot store this file's size: " + path);
    sources.push_back(std::move(source));
  }

  Write(outputFd, kMagic);
  if (!table.empty()) {
    if (table.size() % 2)
      table += '\n';
    Header(outputFd, "//", table.size(), 0, 0, true);
    Write(outputFd, table);
  }
  std::vector<char> buffer(65536);
  for (const auto &source : sources) {
    control.Check();
    FD input{open(source.path.c_str(),
                  O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC)};
    Require(input.value >= 0, "Cannot read Unix ar source: " + source.path);
    VerifySame(input.value, source.path, source.state);
    const auto size = uint64_t(source.state.st_size) + source.extraName.size();
    Header(outputFd, source.headerName, size, source.state.st_mtime,
           source.state.st_mode);
    Write(outputFd, source.extraName);
    for (off_t at = 0; at < source.state.st_size;) {
      control.Check();
      const auto count =
          std::min<uint64_t>(buffer.size(), source.state.st_size - at);
      ReadExact(input.value, buffer.data(), count, at);
      Write(outputFd, std::string_view(buffer.data(), count));
      if (hooks.progress)
        hooks.progress(source.path, count);
      at += count;
    }
    if (size % 2)
      Write(outputFd, "\n");
    VerifySame(input.value, source.path, source.state);
  }
  control.Check();
  for (const auto &source : sources) {
    struct stat named;
    Require(!lstat(source.path.c_str(), &named) &&
                SameState(source.state, named),
            "Source changed while creating Unix ar: " + source.path);
  }
}
} // namespace Listi
