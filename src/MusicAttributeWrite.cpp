// SPDX-License-Identifier: MIT
#include "MusicAttributeWrite.h"
#include "DisplayPathBytes.h"
#include "PlainUtf8.h"
#include "VirtualFile.h"

#include <fs_info.h>
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <unistd.h>

namespace Listi {
namespace {
struct stat LocalTrack(const std::string &path) {
  struct stat st;
  fs_info volume;
  if (path.empty() || path.front() != '/' || !IsMusicFilename(path) ||
      lstat(path.c_str(), &st) || !S_ISREG(st.st_mode) ||
      fs_stat_dev(st.st_dev, &volume) != B_OK || strcmp(volume.fsh_name, "bfs") ||
      (volume.flags & B_FS_IS_SHARED))
    throw std::runtime_error("Select one supported regular music file on a local BFS volume.");
  return st;
}

bool ReadOnlyTrack(const std::string &path, const struct stat &st) {
  fs_info info;
  return fs_stat_dev(st.st_dev, &info) != B_OK || (info.flags & B_FS_IS_READONLY) ||
         !(st.st_mode & 0222) || access(path.c_str(), W_OK) != 0;
}

bool SameValue(const std::optional<FileAttribute> &a, const std::optional<FileAttribute> &b) {
  return a.has_value() == b.has_value() &&
      (!a || (a->type == b->type && a->size == b->size && a->bytes == b->bytes));
}
}

MusicAttributeWrite::MusicAttributeWrite(const std::string &path)
    : revision(LocalTrack(path)), properties(path),
      choice{{path, MusicFileStamp(revision)}, RecognizedMusicTags(path, revision)},
      readOnly(ReadOnlyTrack(path, revision)) {
  Add("Audio:Artist", B_STRING_TYPE, choice.tags.artist);
  Add("Media:Title", B_STRING_TYPE, choice.tags.title);
  Add("Audio:Album", B_STRING_TYPE, choice.tags.album);
  if (choice.tags.track > 0) Add("Audio:Track", B_INT32_TYPE, std::to_string(choice.tags.track));
  if (fields.empty()) throw std::runtime_error("No current accepted music choice for this file.");
  if (!SameLocalRevision(revision, LocalTrack(path)))
    throw std::runtime_error("File changed while reading the preview. Reopen it.");
}

void MusicAttributeWrite::Add(const char *name, type_code type, const std::string &value) {
  if (value.empty()) return;
  auto old = properties.Inspect(name, revision.st_dev, revision.st_ino);
  std::string before = "(not set)";
  bool selectable = !readOnly;
  if (old) {
    // Native taggers sometimes store a valid CSTR without its trailing NUL.
    if (!old->editable && old->type == B_STRING_TYPE && !old->bytes.empty() &&
        old->size == off_t(old->bytes.size()) && old->size <= 4096) {
      std::string plain(old->bytes.begin(), old->bytes.end());
      if (ValidPlainUtf8(plain)) {
        old->editable = true;
        old->text = std::move(plain);
      }
    }
    before = old->text.empty() ? "(empty)" : DisplayPathBytes(old->text);
    if (old->type != type || !old->editable) {
      before += " (" + AttributeTypeName(old->type) + "; preserved)";
      selectable = false;
    } else if (value == old->text) {
      selectable = false;
    }
  }
  auto after = DisplayPathBytes(value);
  try {
    EncodeAttribute(type, value);
  } catch (const std::runtime_error &) {
    selectable = false;
    after += " (not representable)";
  }
  fields.push_back({name, before, std::move(after), type, selectable});
  proposals.push_back({std::move(old), value});
}

size_t MusicAttributeWrite::Apply(const std::vector<size_t> &indices) {
  if (readOnly || ReadOnlyTrack(choice.source.path, revision))
    throw std::runtime_error("The file or its BFS volume is read-only. No fields written.");
  if (indices.empty()) throw std::runtime_error("Choose at least one changed field.");
  std::vector<bool> selected(fields.size());
  for (const auto i : indices) {
    if (i >= fields.size() || !fields[i].selectable || selected[i])
      throw std::runtime_error("Invalid field selection. No fields written.");
    selected[i] = true;
  }
  size_t confirmed = 0;
  try {
    ApplyRecognizedMusicAttributes(choice, [&] {
      const auto &path = choice.source.path;
      if (!SameLocalRevision(revision, LocalTrack(path)))
        throw std::runtime_error("File changed since the preview. Reopen it.");
      for (const auto i : indices) {
        const auto current = properties.Inspect(fields[i].name, revision.st_dev, revision.st_ino);
        if (!SameValue(current, proposals[i].original))
          throw std::runtime_error(fields[i].name + " changed since the preview. Reopen it.");
      }
      auto current = revision;
      for (const auto i : indices) {
        const auto &field = fields[i];
        const auto &proposed = proposals[i];
        current = properties.SaveAtRevision(proposed.original ? &*proposed.original : nullptr,
                                            field.name, field.type, proposed.value, current);
        ++confirmed;
      }
      return current;
    });
  } catch (const std::exception &error) {
    throw std::runtime_error(std::to_string(confirmed) + " of " + std::to_string(indices.size()) +
        " selected fields confirmed. " + error.what());
  }
  return confirmed;
}
}
