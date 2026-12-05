// SPDX-License-Identifier: MIT
#include "DuplicateAttributes.h"
#include "ManifestFiles.h"
#include "Sha256.h"
#include <algorithm>
#include <array>
#include <dirent.h>
#include <fs_attr.h>
#include <fs_info.h>
#include <memory>

namespace Listi {
using namespace ManifestFiles;

DuplicateAttributes ReadDuplicateAttributes(int root, const DuplicateFile &file, const TransferControl &control) {
  fs_info volume;
  Require(!fs_stat_dev(file.revision.st_dev, &volume) && (volume.flags & B_FS_HAS_ATTR),
          "volume attribute support could not be verified");
  Descriptor fd(OpenFile(root, file.path.substr(1)));
  struct stat opened;
  Require(!fstat(fd.fd, &opened) && SameRevision(opened, file.revision),
          "file changed before reading attributes");
  std::unique_ptr<DIR, decltype(&fs_close_attr_dir)> dir(fs_fopen_attr_dir(fd.fd), fs_close_attr_dir);
  Require(bool(dir), "cannot open attribute directory");
  DuplicateAttributes result;
  std::array<char, 16384> buffer;
  for (;;) {
    control.Check();
    errno = 0;
    const auto *entry = fs_read_attr_dir(dir.get());
    if (!entry) {
      Require(!errno, "cannot enumerate all attributes");
      break;
    }
    const std::string name(entry->d_name);
    attr_info attr;
    if (fs_stat_attr(fd.fd, name.c_str(), &attr) || attr.size < 0)
      throw std::runtime_error("cannot inspect " + name);
    Sha256 hash;
    for (off_t offset = 0; offset < attr.size;) {
      control.Check();
      const auto count = std::min<off_t>(buffer.size(), attr.size - offset);
      const auto got = fs_read_attr(fd.fd, name.c_str(), attr.type, offset, buffer.data(), count);
      if (got < 0 && errno == EINTR) continue;
      if (got <= 0 || got > count) throw std::runtime_error("cannot read " + name);
      hash.Update(buffer.data(), got);
      offset += got;
    }
    attr_info after;
    if (fs_stat_attr(fd.fd, name.c_str(), &after) || attr.type != after.type || attr.size != after.size)
      throw std::runtime_error("attribute changed: " + name);
    Require(result.emplace(name, DuplicateAttribute{attr.type, attr.size, hash.Finish()}).second,
            "attribute directory changed");
  }
  return result;
}

std::string CompareDuplicateAttributes(const DuplicateAttributes &reference, const DuplicateAttributes &other) {
  size_t differences = 0;
  std::string details;
  auto note = [&](const std::string &name, const char *difference) {
    if (++differences <= 8) {
      if (!details.empty()) details += ", ";
      details += name + " (" + difference + ")";
    }
  };
  for (const auto &[name, attr] : reference) {
    const auto found = other.find(name);
    if (found == other.end()) note(name, "missing");
    else if (found->second.type != attr.type) note(name, "type differs");
    else if (found->second.size != attr.size || found->second.digest != attr.digest) note(name, "value differs");
  }
  for (const auto &[name, attr] : other) {
    if (!reference.count(name)) note(name, "additional");
  }
  if (!differences) return "match reference";
  if (differences > 8) details += ", and " + std::to_string(differences - 8) + " more";
  return "differ from reference: " + details;
}
}
