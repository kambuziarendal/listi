// SPDX-License-Identifier: MIT
#include "BulkRename.h"
#include "BoundedNameRegex.h"
#include "BulkRenameInternal.h"
#include "JobSnapshot.h"
#include "NamedEntry.h"
#include "RenameDate.h"
#include <deque>
#include <fs_info.h>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>

namespace Listi {
namespace BulkRenameInternal {
bool SameNode(const struct stat &st, const NodeIdentity &identity) {
  return st.st_dev == static_cast<dev_t>(identity.device) &&
         st.st_ino == static_cast<ino_t>(identity.inode);
}

std::string Stamp(const struct stat &st) {
  std::ostringstream out;
  out << st.st_dev << ':' << st.st_ino << ':' << st.st_mode << ':' << st.st_nlink
      << ':' << st.st_uid << ':' << st.st_gid << ':' << st.st_size
      << ':' << st.st_mtim.tv_sec << ':' << st.st_mtim.tv_nsec
      << ':' << st.st_ctim.tv_sec << ':' << st.st_ctim.tv_nsec
      << ':' << st.st_crtim.tv_sec << ':' << st.st_crtim.tv_nsec;
  return out.str();
}

void RequireRegular(const struct stat &st, const Job &job) {
  if (!S_ISREG(st.st_mode) || st.st_dev != static_cast<dev_t>(job.expectedDestination.device))
    throw std::runtime_error("Bulk rename supports ordinary files on the selected volume.");
  if (st.st_nlink != 1)
    throw std::runtime_error("Files with multiple hard links are not supported by bulk rename.");
  fs_info volume{};
  if (fs_stat_dev(st.st_dev, &volume) ||
      (volume.flags & (B_FS_IS_READONLY | B_FS_IS_SHARED)) ||
      !(volume.flags & B_FS_HAS_ATTR))
    throw std::runtime_error("Bulk rename requires a writable local volume with Haiku attributes.");
}

void InspectFolder(const Job &job) {
  struct stat st;
  if ((job.action != Action::BulkRename && job.action != Action::UndoBulkRename) ||
      job.destinationFolder.empty() ||
      job.destinationFolder.front() != '/' ||
      stat(job.destinationFolder.c_str(), &st) || !S_ISDIR(st.st_mode) ||
      !SameNode(st, job.expectedDestination))
    throw std::runtime_error("The selected folder changed or is unavailable.");
}

std::string ReplaceRegex(const std::string &stem, const regex_t *pattern,
                         const std::string &replacement) {
  std::string result;
  size_t offset = 0;
  for (;;) {
    regmatch_t matches[10];
    const int status = regexec(pattern, stem.c_str() + offset, 10, matches,
                               offset == 0 ? 0 : REG_NOTBOL);
    if (status == REG_NOMATCH) {
      result.append(stem, offset, std::string::npos);
      break;
    }
    if (status != 0)
      throw std::runtime_error("Could not match the regular expression.");

    result.append(stem, offset, matches[0].rm_so);
    for (size_t i = 0; i < replacement.size(); ++i) {
      const char next = i + 1 < replacement.size() ? replacement[i + 1] : '\0';
      if (replacement[i] != '$' || (next != '$' && (next < '0' || next > '9'))) {
        result += replacement[i];
        continue;
      }
      ++i;
      if (next == '$') {
        result += '$';
      } else {
        const auto &group = matches[next - '0'];
        if (group.rm_so >= 0)
          result.append(stem, offset + group.rm_so, group.rm_eo - group.rm_so);
      }
    }
    offset += matches[0].rm_eo;
    if (matches[0].rm_so == matches[0].rm_eo) {
      if (offset == stem.size())
        break;
      // Advance past the empty match without cutting a UTF-8 character.
      do {
        result += stem[offset++];
      } while (offset < stem.size() && (stem[offset] & 0xc0) == 0x80);
    }
  }
  return result;
}

std::string NewName(const std::string &path, const struct stat &source,
                    const BulkRenameOptions &options, size_t index,
                    const regex_t *pattern) {
  const auto leaf = Leaf(path);
  std::string stem = leaf, extension;
  const auto dot = leaf.find_last_of('.');
  if (!S_ISDIR(source.st_mode) && dot != std::string::npos && dot > 0 && dot + 1 < leaf.size()) {
    stem = leaf.substr(0, dot);
    extension = leaf.substr(dot);
  }
  if (pattern) {
    stem = ReplaceRegex(stem, pattern, options.replacement);
  } else if (!options.search.empty()) {
    size_t pos = 0;
    while ((pos = stem.find(options.search, pos)) != std::string::npos) {
      stem.replace(pos, options.search.size(), options.replacement);
      pos += options.replacement.size();
    }
  }
  std::string number;
  if (options.number) {
    number = std::to_string(uint64_t(options.start) + index);
    if (number.size() < options.digits)
      number.insert(0, options.digits - number.size(), '0');
    number.insert(0, " ");
  }
  std::string prefix = options.prefix, suffix = options.suffix;
  if (options.expandDate) {
    const auto date = S_ISREG(source.st_mode) ? LocalCalendarDate(source.st_mtime) : "";
    prefix = ExpandRenameDate(prefix, date);
    suffix = ExpandRenameDate(suffix, date);
  }
  if (options.expandCapture && (prefix.find("{exifdate}") != std::string::npos ||
                                suffix.find("{exifdate}") != std::string::npos)) {
    const auto date = ReadRenameCaptureDate(path, source);
    prefix = ExpandCaptureDate(prefix, date);
    suffix = ExpandCaptureDate(suffix, date);
  }
  return prefix + stem + suffix + number + extension;
}

// A target may be occupied only by the exact selected name that will move.
void CheckTargets(BulkRenamePreview &preview) {
  std::map<std::string, size_t> counts;
  std::set<std::string> leaving;
  for (const auto &row : preview.rows) {
    if (row.error.empty()) {
      ++counts[row.after];
      if (row.before != row.after)
        leaving.insert(row.before);
    }
  }
  std::map<std::string, size_t> needsVacant;
  std::deque<size_t> blocked;
  for (size_t i = 0; i < preview.rows.size(); ++i) {
    auto &row = preview.rows[i];
    if (row.error.empty() && row.before != row.after) {
      ++preview.changed;
      try {
        if (counts[row.after] > 1)
          throw std::runtime_error("More than one entry has this new name.");
        ValidateEntryLeaf(row.after);
        if (!leaving.count(row.after))
          ValidateNewEntryName(preview.job.destinationFolder, row.after);
        else
          needsVacant.emplace(row.after, i);
      } catch (const std::runtime_error &error) {
        row.error = error.what();
      }
    }
    if (!row.error.empty())
      blocked.push_back(i);
  }
  // A blocked rename will not release its original name. Follow the chain
  // backwards so that no dependent row is advertised as ready.
  while (!blocked.empty()) {
    const size_t blockingRow = blocked.front();
    const auto &occupied = preview.rows[blockingRow].before;
    blocked.pop_front();
    ++preview.blocked;
    const auto dependent = needsVacant.find(occupied);
    if (dependent != needsVacant.end()) {
      preview.rows[dependent->second].error =
          "Row " + std::to_string(blockingRow + 1) + " is blocked and cannot release this name.";
      blocked.push_back(dependent->second);
    }
  }
}

} // namespace BulkRenameInternal

using namespace BulkRenameInternal;

Job FreezeBulkRename(const std::string &folder,
                     const std::vector<std::string> &selection,
                     const std::map<std::string, NodeIdentity> &expected) {
  if (selection.size() < 2 || folder.empty() || folder.front() != '/')
    throw std::runtime_error(
        "Select at least two entries in one local folder.");
  Job job;
  job.action = Action::BulkRename;
  job.sources = selection;
  job.expectedSources = expected;
  std::set<std::string> unique;
  for (const auto &source : selection) {
    if (Join(folder, Leaf(source)) != source ||
        !unique.insert(source).second)
      throw std::runtime_error(
          "Select distinct entries in the current local folder.");
  }
  FreezeLocalJob(job, folder);
  InspectFolder(job);
  for (const auto &source : selection)
    InspectRenameSource(job, source);
  return job;
}

BulkRenamePreview PreviewBulkRename(const Job &job,
                                    const BulkRenameOptions &options) {
  BulkRenamePreview preview;
  preview.job = job;
  preview.job.bulkNames.clear();
  preview.job.bulkMusicTemplate = options.musicTemplate;
  preview.job.bulkSourceStamps.clear();
  std::optional<BoundedNameRegex> pattern;
  try {
    InspectFolder(job);
    if (!options.musicTemplate && options.number && (options.digits < 1 || options.digits > 9))
      throw std::runtime_error("Number width must be from 1 to 9.");
    if (!options.musicTemplate && options.regex && !options.search.empty()) {
      pattern.emplace(options.search);
      if (!pattern->Error().empty())
        throw std::runtime_error("Invalid regular expression: " + pattern->Error());
    }
  } catch (const std::runtime_error &error) {
    preview.error = error.what();
    return preview;
  }
  for (size_t i = 0; i < job.sources.size(); ++i) {
    const auto &source = job.sources[i];
    BulkRenameRow row{Leaf(source), "", ""};
    try {
      const auto metadata = InspectRenameSource(job, source);
      const auto submitted = job.bulkSourceStamps.find(source);
      if (submitted != job.bulkSourceStamps.end() && submitted->second != Stamp(metadata))
        throw std::runtime_error("This source changed after the original preview. Start a new bulk rename.");
      const auto override = options.overrides.find(source);
      if (options.musicTemplate)
        row.after = MusicName(source, metadata, *options.musicTemplate);
      else if (override != options.overrides.end())
        row.after = override->second;
      else
        row.after = NewName(source, metadata, options, i, pattern ? pattern->Get() : nullptr);
      if (row.before != row.after)
        RequireRegular(metadata, job);
      if (Stamp(InspectRenameSource(job, source)) != Stamp(metadata))
        throw std::runtime_error("The selected entry changed during preview.");
      preview.job.bulkNames.emplace(source, row.after);
      preview.job.bulkSourceStamps.emplace(source, Stamp(metadata));
    } catch (const std::runtime_error &error) {
      row.error = error.what();
    }
    preview.rows.push_back(std::move(row));
  }
  CheckTargets(preview);
  return preview;
}

} // namespace Listi
