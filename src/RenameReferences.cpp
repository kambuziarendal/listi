// SPDX-License-Identifier: MIT
#include "RenameReferences.h"
#include "BulkRenameInternal.h"
#include "DisplayPathBytes.h"
#include "FileSearch.h"
#include "ManifestFiles.h"
#include "NamedEntry.h"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <sstream>

namespace Listi {
namespace {
using namespace ManifestFiles;
constexpr size_t maxDocument = 256 * 1024, maxTotal = 4 * 1024 * 1024;
struct Hits {
  size_t documents = 0, skipped = 0, unsupported = 0, matched = 0, bytes = 0;
  std::string lines;
};

std::string ReadDocument(int root, const std::string &prefix, const std::string &name,
                         const SearchHit &hit, size_t &budget) {
  Descriptor file(OpenFile(root, name));
  struct stat st;
  if (fstat(file.fd, &st)) SystemError("Read document metadata");
  Require(st.st_dev == hit.device && st.st_ino == hit.node && st.st_size >= 0 &&
          static_cast<uint64_t>(st.st_size) <= maxDocument && static_cast<uint64_t>(st.st_size) <= maxTotal - budget,
          "Document changed or exceeds review limits.");
  budget += size_t(st.st_size);
  std::string data(st.st_size, '\0');
  size_t offset = 0;
  while (offset < data.size()) {
    auto n = read(file.fd, data.data() + offset, data.size() - offset);
    if (n < 0 && errno == EINTR) continue;
    Require(n > 0, "Incomplete document.");
    offset += size_t(n);
  }
  CheckNamed(root, prefix, name, st);
  Require(data.find('\0') == data.npos, "Not plain text.");
  return data;
}

// Accept one simple inline link (also in ordinary prose) or a standalone
// reference definition. Do not guess at nested or escaped markup.
std::string MarkdownTarget(const std::string &line) {
  const auto start = line.find('[');
  const auto end = line.find(']', start);
  if (start == line.npos || end == line.npos || end <= start+1 || line[start+1] == '^' ||
      line.find('[', start+1) != line.npos || line.find_first_of("`\\") != line.npos)
    return {};
  std::string target;
  if (line.compare(end, 2, "](") == 0) {
    const auto close = line.find(')', end+2);
    if (close == line.npos) return {};
    target = line.substr(end+2, close-end-2);
  } else if (start == 0 && line.compare(end, 2, "]:") == 0) {
    const auto start = line.find_first_not_of(" \t", end+2);
    if (start == line.npos) return {};
    target = line.substr(start);
  } else return {};
  if (target.size() >= 2 && target.front() == '<' && target.back() == '>')
    target = target.substr(1, target.size()-2);
  else if (target.find_first_of(" ()\t") != target.npos) return {};
  if (target.find_first_of("[]\\<>") != target.npos) return {};
  return target.substr(0, target.find('#'));
}

void InspectLines(const std::string &document, const std::string &text, bool markdown,
                  const std::map<std::string, std::string> &changes, Hits &hits) {
  std::istringstream stream(text);
  std::string line;
  char fence = 0;
  bool comment = false;
  size_t fenceWidth = 0, number = 0;
  while (std::getline(stream, line)) {
    ++number;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (number == 1 && line.compare(0,3,"\xef\xbb\xbf")==0) line.erase(0,3);
    if (line.empty()) continue;
    std::string target = line;
    if (markdown) {
      const auto at = line.find_first_not_of(' ');
      if (at == line.npos) continue;
      if (at <= 3 && (line[at] == '`' || line[at] == '~')) {
        const auto end = line.find_first_not_of(line[at], at);
        const size_t n = (end == line.npos ? line.size() : end) - at;
        if (!fence && n >= 3) { fence = line[at]; fenceWidth = n; continue; }
        if (fence == line[at] && n >= fenceWidth &&
            line.find_first_not_of(" \t", at+n) == line.npos) { fence = 0; continue; }
      }
      if (fence || at > 3 || line[at]=='\t') continue;
      if (comment || line.find("<!--") != line.npos) {
        comment = line.rfind("-->") == line.npos ||
            (line.rfind("<!--") != line.npos && line.rfind("<!--") > line.rfind("-->"));
        continue;
      }
      if (line.find('[') == line.npos) continue;
      target = MarkdownTarget(line.substr(at));
      if (target.empty()) { ++hits.unsupported; continue; }
    } else if (line.front() == '#') continue;
    // Only literal paths to direct children of the rename root. Do not
    // collapse a/b/../c through an unverified directory or symlink.
    if (target.size() >= PATH_MAX) { ++hits.unsupported; continue; }
    auto parent = std::filesystem::path(document).parent_path();
    while (target.compare(0,2,"./")==0) target.erase(0,2);
    while (target.compare(0,3,"../")==0 && !parent.empty()) {
      parent = parent.parent_path();
      target.erase(0,3);
    }
    if (target.empty() || target=="." || target==".." ||
        target.find_first_of("/\\:%?") != target.npos) { ++hits.unsupported; continue; }
    if (!parent.empty()) continue;
    const auto found = changes.find(target);
    if (found == changes.end()) continue;
    ++hits.matched;
    if (hits.matched <= 100 && hits.lines.size() < 24000)
      hits.lines += "\n" + DisplayPathBytes(document) + ":" + std::to_string(number) +
          "  " + DisplayPathBytes(target) +
          (found->second.empty() ? "" : " -> " + DisplayPathBytes(found->second));
  }
}

std::string ScanReferences(const std::string &folderPath, NodeIdentity expectedFolder,
                           const std::map<std::string, std::string> &changes,
                           const std::function<bool()> &proceed) {
  using namespace ManifestFiles;
  Descriptor root(open(folderPath.c_str(), O_RDONLY|O_DIRECTORY|O_CLOEXEC));
  struct stat folder;
  Require(root.fd >= 0 && !fstat(root.fd,&folder), "Cannot open project folder.");
  CheckIdentity(folder, expectedFolder);
  const auto prefix = folderPath == "/" ? "/" : folderPath + "/";
  SearchRequest request;
  request.root = folderPath;
  request.flat = true;
  request.visitLimit = request.resultLimit = 10000;
  Hits hits;
  const auto scan = SearchFiles(request, proceed, [&](const SearchHit &file) {
    auto ext = std::filesystem::path(file.path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c){return std::tolower(c);});
    if (ext != ".md" && ext != ".m3u8") return true;
    if (file.device != folder.st_dev || file.path.compare(0,prefix.size(),prefix)!=0) {
      ++hits.skipped;
      return true;
    }
    const auto name = file.path.substr(prefix.size());
    try {
      ValidateRelative(name);
      auto data = ReadDocument(root.fd,prefix,name,file,hits.bytes);
      InspectLines(name,data,ext==".md",changes,hits);
      ++hits.documents;
    } catch (const std::runtime_error &) { ++hits.skipped; }
    return true;
  });
  if (!scan.error.empty()) throw std::runtime_error(scan.error);
  return "Folder: " + DisplayPathBytes(folderPath) +
      "\nMatching lines: " + std::to_string(hits.matched) + "; documents read: " + std::to_string(hits.documents) +
      ".\nSkipped documents: " + std::to_string(hits.skipped) + "; unsupported link/path lines: " +
      std::to_string(hits.unsupported) + "; skipped scan entries: " + std::to_string(scan.skipped) + "." +
      (scan.limited || scan.cancelled || scan.capped ? " Scan incomplete." : "") +
      "\nLocal .md and .m3u8 files only; no symlinks or other volumes. Up to 256 KiB per document, 4 MiB total."
      "\nLiteral relative M3U8 paths, simple Markdown links and standalone definitions only. Not a full Markdown parser." +
      "\nObserved during review; no reference was rewritten." + hits.lines +
      (hits.matched > size_t(std::count(hits.lines.begin(),hits.lines.end(),'\n')) ? "\nAdditional matches not displayed." : "");
}
}

std::string ReviewRenameReferences(const BulkRenamePreview &plan, const std::function<bool()> &proceed) {
  using namespace ManifestFiles;
  const auto &job = plan.job;
  auto validate = [&] {
    BulkRenameInternal::InspectFolder(job);
    for (const auto &entry : job.bulkSourceStamps) {
      Require(proceed(), "Review closed.");
      try {
        Require(BulkRenameInternal::Stamp(InspectRenameSource(job, entry.first)) == entry.second,
                "The source changed since preview.");
      } catch (const std::runtime_error &e) {
        throw std::runtime_error(DisplayPathBytes(entry.first) + ": " + e.what());
      }
    }
  };
  validate();
  std::map<std::string, std::string> changes;
  for (const auto &row : plan.rows)
    if (row.before != row.after) changes.emplace(row.before,row.after);
  auto report = ScanReferences(job.destinationFolder, job.expectedDestination, changes, proceed);
  validate();
  return report;
}

std::string ReviewMoveReferences(const MoveReferenceSelection &selection, const std::function<bool()> &proceed) {
  using namespace ManifestFiles;
  Require(Parent(selection.path) == selection.folder && selection.fileIdentity.device >= 0 &&
          selection.folderIdentity.device >= 0 && selection.folderIdentity.inode >= 0 &&
          selection.fileIdentity.inode >= 0, "Select a file in the current project folder.");
  auto inspect = [&] {
    struct stat folder, file;
    Require(stat(selection.folder.c_str(), &folder) == 0 && S_ISDIR(folder.st_mode),
            "The selected folder is unavailable.");
    CheckIdentity(folder, selection.folderIdentity);
    Require(lstat(selection.path.c_str(), &file) == 0 && S_ISREG(file.st_mode) &&
            file.st_dev == folder.st_dev, "Select one regular local file (not a link).");
    CheckIdentity(file, selection.fileIdentity);
    return file;
  };
  const auto before = inspect();
  const auto name = std::filesystem::path(selection.path).filename().string();
  auto report = ScanReferences(selection.folder, selection.folderIdentity, {{name, {}}}, proceed);
  Require(SameRevision(before, inspect()), "The selected file changed during review.");
  return "References to " + DisplayPathBytes(selection.path) +
      " before moving it out of this folder. No move is queued.\n" + report;
}
}
