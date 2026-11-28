// SPDX-License-Identifier: MIT
#include "BulkRename.h"
#include "JobSnapshot.h"
#include "NamedEntry.h"
#include <deque>
#include <map>
#include <set>
#include <stdexcept>
#include <sys/stat.h>

namespace Listi {
namespace {
bool SameNode(const struct stat &st, const NodeIdentity &identity) {
  return st.st_dev == static_cast<dev_t>(identity.device) &&
         st.st_ino == static_cast<ino_t>(identity.inode);
}

bool InspectSource(const Job &job, const std::string &source) {
  const auto before = Leaf(source);
  const auto original = job.expectedSources.find(source);
  struct stat st;
  if (before.empty() || before == "." || before == ".." ||
      Join(job.destinationFolder, before) != source ||
      original == job.expectedSources.end() || lstat(source.c_str(), &st) ||
      !SameNode(st, original->second))
    throw std::runtime_error("The selected entry changed or is unavailable.");
  if (S_ISDIR(st.st_mode) &&
      st.st_dev != static_cast<dev_t>(job.expectedDestination.device))
    throw std::runtime_error("Mounted volumes cannot be renamed.");
  return S_ISDIR(st.st_mode);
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

std::string NewName(const std::string &leaf, bool folder,
                    const BulkRenameOptions &options, size_t index) {
  std::string stem = leaf, extension;
  const auto dot = leaf.find_last_of('.');
  if (!folder && dot != std::string::npos && dot > 0 && dot + 1 < leaf.size()) {
    stem = leaf.substr(0, dot);
    extension = leaf.substr(dot);
  }
  if (!options.search.empty()) {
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
  return options.prefix + stem + options.suffix + number + extension;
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
    const auto &occupied = preview.rows[blocked.front()].before;
    blocked.pop_front();
    ++preview.blocked;
    const auto dependent = needsVacant.find(occupied);
    if (dependent != needsVacant.end()) {
      preview.rows[dependent->second].error =
          "Another blocked entry cannot release this name.";
      blocked.push_back(dependent->second);
    }
  }
}

} // namespace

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
    InspectSource(job, source);
  return job;
}

BulkRenamePreview PreviewBulkRename(const Job &job,
                                    const BulkRenameOptions &options) {
  BulkRenamePreview preview;
  preview.job = job;
  preview.job.bulkNames.clear();
  try {
    InspectFolder(job);
    if (options.number && (options.digits < 1 || options.digits > 9))
      throw std::runtime_error("Number width must be from 1 to 9.");
  } catch (const std::runtime_error &error) {
    preview.error = error.what();
    return preview;
  }
  for (size_t i = 0; i < job.sources.size(); ++i) {
    const auto &source = job.sources[i];
    BulkRenameRow row{Leaf(source), "", ""};
    try {
      const auto folder = InspectSource(job, source);
      const auto override = options.overrides.find(source);
      row.after = override == options.overrides.end()
                      ? NewName(row.before, folder, options, i)
                      : override->second;
      preview.job.bulkNames.emplace(source, row.after);
    } catch (const std::runtime_error &error) {
      row.error = error.what();
    }
    preview.rows.push_back(std::move(row));
  }
  CheckTargets(preview);
  return preview;
}

Result RunBulkRename(const Job &job, const Hooks &hooks) {
  Result result;
  if (hooks.proceed && !hooks.proceed()) {
    result.cancelled = true;
    return result;
  }
  // O_EXCL claims a name only at creation. Another writer can replace a
  // placeholder before rename(), which would then overwrite their entry.
  // A regular-file placeholder cannot be replaced by a directory either.
  // Keep apply and undo read-only, including jobs from older versions.
  result.errors.push_back(kBulkRenamePreviewOnly);
  for (const auto &source : job.sources) {
    const auto name = job.bulkNames.find(source);
    const auto target = name == job.bulkNames.end() ? std::string() :
                        Join(job.destinationFolder, name->second);
    result.outcomes.push_back({source, target, "unprocessed", kBulkRenamePreviewOnly});
  }
  return result;
}
} // namespace Listi
