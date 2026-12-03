// SPDX-License-Identifier: MIT
#pragma once

#include "FileProperties.h"
#include "MusicRecognitionStore.h"

namespace Listi {
struct MusicAttributeField {
  std::string name, before, after;
  type_code type;
  bool selectable;
};

// One pinned preview for one already accepted recording. No tag is written by
// construction. Apply writes only explicitly selected, still-current fields.
class MusicAttributeWrite {
public:
  explicit MusicAttributeWrite(const std::string &path);
  const std::vector<MusicAttributeField> &Fields() const { return fields; }
  bool ReadOnly() const { return readOnly; }
  size_t Apply(const std::vector<size_t> &indices);

private:
  struct Proposal {
    std::optional<FileAttribute> original;
    std::string value;
  };
  struct stat revision;
  PropertySession properties;
  MusicChoice choice;
  bool readOnly = false;
  std::vector<MusicAttributeField> fields;
  std::vector<Proposal> proposals;

  void Add(const char *name, type_code type, const std::string &value);
};
}
