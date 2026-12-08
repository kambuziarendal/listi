// SPDX-License-Identifier: MIT
#include "MediaOrganizer.h"
#include "BulkRenameInternal.h"
#include "DirectoryFinalization.h"
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <strings.h>
#include "NamedEntry.h"
#include "PlainUtf8.h"
#include "VirtualFile.h"
#include <TypeConstants.h>
#include <StorageDefs.h>
#include <set>
#include <fs_attr.h>
#include <fs_info.h>
#include <filesystem>
#include <regex>
#include <algorithm>

namespace Listi {
namespace fs = std::filesystem;
namespace {
const char groupKey[] = "Listi:MediaGroup";
void Require(bool ok, const std::string& reason) {
  if (!ok) throw std::runtime_error(reason);
}
struct Descriptor {
  int fd;
  ~Descriptor() { if (fd >= 0) close(fd); }
};
std::string Title(std::string value) {
  for (auto& ch : value) if (ch == '.' || ch == '_') ch = ' ';
  return value;
}
bool Safe(const std::string& text) {
  return !text.empty() && text.front() != '.' && ValidPlainUtf8(text) &&
    text.find_first_of("/\\\r\n\t") == std::string::npos && text.size() < B_FILE_NAME_LENGTH;
}
void ReadGroup(const std::string& path, const struct stat& expected, OrganizeRow& row) {
  Descriptor file{open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC)};
  struct stat current{};
  Require(file.fd >= 0 && !fstat(file.fd,&current) && SameLocalRevision(expected,current),
          "Source changed: " + path);
  attr_info info{};
  if (fs_stat_attr(file.fd, groupKey, &info)) {
    Require(errno == ENOENT, "Cannot inspect group: " + path);
    return;
  }
  row.hasGroup = true;
  row.savedGroup = "(unrecognized attribute)";
  if (info.type != B_STRING_TYPE || info.size < 2 || info.size > B_FILE_NAME_LENGTH) return;
  std::string text(info.size, '\0');
  if (fs_read_attr(file.fd, groupKey, info.type, 0, text.data(), info.size) != info.size) return;
  if (text.back() == '\0') text.pop_back();
  if (Safe(text)) row.savedGroup = text;
}
bool VideoName(const fs::path& name, OrganizeRow& row) {
  static const std::regex episode(R"(^(.+?)[ ._-]+[Ss]([0-9]{2})[Ee]([0-9]{2})$)");
  static const std::regex movie(R"(^(.+?)[ ._-]+(?:\(((?:19|20)[0-9]{2})\)|((?:19|20)[0-9]{2}))$)");
  std::smatch m;
  const auto stem = name.stem().string();
  if (std::regex_match(stem, m, episode)) {
    row.kind = OrganizeScope::Series;
    const auto series = Title(m[1]);
    row.group = series + " - Season " + m[2].str();
    row.leaf = series + " - S" + m[2].str() + "E" + m[3].str() + name.extension().string();
  } else if (std::regex_match(stem, m, movie)) {
    row.kind = OrganizeScope::Movies;
    row.group = Title(m[1]) + " (" + (m[2].matched ? m[2].str() : m[3].str()) + ")";
    row.leaf = row.group + name.extension().string();
  } else return false;
  return Safe(row.group) && Safe(row.leaf);
}
void VerifyMember(const OrganizePlan& plan, const std::string& name) {
  struct stat now{};
  Require(!lstat(Join(plan.path,name).c_str(), &now) &&
          SameLocalRevision(plan.members.at(name), now), "Changed since preview: " + name);
}
}
OrganizePlan PreviewOrganizer(const std::string& path, dev_t dev, ino_t ino, OrganizeScope scope) {
  OrganizePlan plan;
  plan.path = path;
  PinnedDirectory root(path,dev,ino);
  fs_info volume{};
  Require(!lstat(path.c_str(), &plan.folder) && S_ISDIR(plan.folder.st_mode) &&
          !fs_stat_dev(dev,&volume) && !(volume.flags & B_FS_IS_SHARED), "Choose a local folder.");
  plan.bfs = !strcmp(volume.fsh_name,"bfs");
  std::map<std::string, std::vector<std::string>> videoStems;
  for (const auto& entry : fs::directory_iterator(path)) {
    const auto name = entry.path().filename().string();
    struct stat st{};
    Require(!fstatat(root.Descriptor(), name.c_str(), &st, AT_SYMLINK_NOFOLLOW), "Folder changed.");
    plan.members[name] = st;
    if (name.front() == '.' || !S_ISREG(st.st_mode) || st.st_dev != dev) continue;
    OrganizeRow row;
    row.source = name;
    LocalMediaKind kind;
    try { kind = ClassifyLocalMediaFile(entry.path(),st); }
    catch (const std::runtime_error&) { VerifyMember(plan,name); continue; }
    if (kind == LocalMediaKind::Video) {
      videoStems[entry.path().stem().string()].push_back(name);
      if (!VideoName(name,row)) continue;
    } else if (kind == LocalMediaKind::Audio && !strcasecmp(entry.path().extension().c_str(),".mp3")) {
      try {
        const auto field = [&](const std::string& pattern) {
          auto value = BulkRenameInternal::MusicName(entry.path(),st,pattern);
          return value.substr(0,value.size()-entry.path().extension().string().size());
        };
        row.group = field("{artist} - {album}");
        row.leaf = field("{track} - {title}") + entry.path().extension().string();
      } catch (const std::exception&) { continue; }
      if (!Safe(row.group) || !Safe(row.leaf)) continue;
    } else continue;
    if (scope == OrganizeScope::All || scope == row.kind) plan.rows.push_back(row);
  }
  std::map<std::string,OrganizeRow> planned;
  for (const auto& row : plan.rows) planned.emplace(row.source,row);
  static const std::regex subtitle(R"(^(.+)\.(srt|ass|vtt)$)",std::regex::icase);
  static const std::regex language(R"(^(.+)\.[a-z]{2,3}(?:-[a-z]{2})?$)",std::regex::icase);
  for (const auto& [name,st] : plan.members) {
    std::smatch suffix;
    if (!S_ISREG(st.st_mode) || st.st_dev != dev || !std::regex_match(name,suffix,subtitle)) continue;
    const auto stem = suffix[1].str();
    auto exact = videoStems.find(stem);
    std::vector<std::string> matches;
    if (exact != videoStems.end()) matches = exact->second;
    if (std::regex_match(stem,suffix,language)) {
      auto localized = videoStems.find(suffix[1].str());
      if (localized != videoStems.end())
        matches.insert(matches.end(),localized->second.begin(),localized->second.end());
    }
    if (matches.size() != 1 || !planned.count(matches.front())) continue;
    auto row = planned.at(matches.front());
    row.leaf = fs::path(row.leaf).stem().string() + name.substr(fs::path(row.source).stem().string().size());
    row.source = name;
    if (Safe(row.leaf)) plan.rows.push_back(row);
  }
  std::sort(plan.rows.begin(),plan.rows.end(),[](const auto& a,const auto& b){return a.source < b.source;});
  std::set<std::string> included;
  for (auto& row : plan.rows) {
    included.insert(row.source);
    if (plan.bfs) ReadGroup(Join(path,row.source),plan.members.at(row.source),row);
  }
  for (const auto& [name,st] : plan.members)
    if (!included.count(name) && !S_ISDIR(st.st_mode)) plan.unchanged.push_back(name);
  root.Verify();
  return plan;
}

std::string OrganizerConflict(const OrganizePlan& plan) {
  std::set<std::pair<std::string,std::string>> names;
  for (const auto& row : plan.rows) {
    if (!names.emplace(row.group,row.leaf).second) return "Duplicate target: "+row.group+"/"+row.leaf;
    auto group = plan.members.find(row.group);
    if (group == plan.members.end()) continue;
    if (!S_ISDIR(group->second.st_mode) || group->second.st_dev != plan.folder.st_dev)
      return "Not a local directory: "+row.group;
    const auto target = Join(Join(plan.path,row.group),row.leaf);
    struct stat st{};
    if (lstat(target.c_str(), &st) == 0) {
      const char* kind = S_ISREG(st.st_mode) ? "file" : S_ISDIR(st.st_mode) ? "folder" :
                         S_ISLNK(st.st_mode) ? "symbolic link" : "special entry";
      return "Target already exists (" + std::string(kind) + "): " + target;
    }
    const int lookupError = errno;
    if (lookupError != ENOENT)
      return "Cannot check target: " + target + " (" + std::strerror(lookupError) + ")";
  }
  return {};
}

void ApplyOrganizer(const OrganizePlan& plan, bool attributes, std::vector<std::string>& results) {
  PinnedDirectory root(plan.path,plan.folder.st_dev,plan.folder.st_ino);
  struct stat current{};
  Require(!fstat(root.Descriptor(), &current) && SameLocalRevision(plan.folder,current),
          "Folder changed; preview again.");
  for (const auto& [name,st] : plan.members) VerifyMember(plan,name);
  if (attributes) Require(plan.bfs,"Grouping attributes require BFS.");
  else {
    const auto conflict = OrganizerConflict(plan);
    Require(conflict.empty(),conflict);
  }
  std::map<std::string,struct stat> groups;
  for (const auto& row : plan.rows) {
    root.Verify();
    VerifyMember(plan,row.source);
    const auto& source = plan.members.at(row.source);
    const auto path = Join(plan.path,row.source);
    if (attributes) {
      if (row.hasGroup) continue;
      Descriptor file{openat(root.Descriptor(),row.source.c_str(),O_RDONLY|O_NOFOLLOW|O_CLOEXEC)};
      Require(file.fd >= 0 && !fstat(file.fd,&current) && SameLocalRevision(source,current),"Source changed: "+path);
      int attr = fs_fopen_attr(file.fd, groupKey,B_STRING_TYPE,O_CREAT|O_EXCL|O_WRONLY);
      Require(attr >= 0,"Cannot create group exclusively: "+path);
      ssize_t count = write(attr,row.group.c_str(),row.group.size()+1);
      int err = fs_close_attr(attr);
      Require(count == ssize_t(row.group.size()+1) && !err,"Unconfirmed group: "+path);
      results.push_back("Grouped: "+row.source);
      continue;
    }
    auto groupPath = Join(plan.path,row.group);
    if (!groups.count(row.group)) {
      auto old = plan.members.find(row.group);
      if (old != plan.members.end()) groups[row.group] = old->second;
      else {
        Require(!mkdirat(root.Descriptor(),row.group.c_str(),0755),"Cannot create "+groupPath);
        results.push_back("Created: "+row.group);
        Require(!fstatat(root.Descriptor(),row.group.c_str(),&current,AT_SYMLINK_NOFOLLOW) &&
                S_ISDIR(current.st_mode) && current.st_dev == plan.folder.st_dev,"Folder changed: "+groupPath);
        groups[row.group] = current;
      }
    }
    const auto& identity = groups.at(row.group);
    PinnedDirectory destination(groupPath,identity.st_dev,identity.st_ino);
    Job copy;
    copy.action = Action::Duplicate;
    copy.sources = {path};
    copy.expectedSources[path] = {source.st_dev,source.st_ino};
    copy.destination = groupPath;
    copy.expectedDestination = {identity.st_dev,identity.st_ino};
    copy.entryName = row.leaf;
    const auto result = Run(copy,{});
    const auto target = Join(groupPath,row.leaf);
    Require(result.errors.empty() && result.completed == 1 && !result.copyLimitations,
            "Source retained; inspect "+target+(result.errors.empty()?"":": "+result.errors.front()));
    results.push_back("Published: "+row.group+"/"+row.leaf);
    root.Verify();
    destination.Verify();
    VerifyMember(plan,row.source);
    struct stat published{};
    Require(!fstatat(destination.Descriptor(),row.leaf.c_str(), &published,AT_SYMLINK_NOFOLLOW) &&
            S_ISREG(published.st_mode) && published.st_size == source.st_size,
            "Cannot confirm publication. Original retained: "+path);
    destination.Flush();
    // Use ordinary recoverable Trash, not unlink: even if another writer
    // removes the published copy the original is available in Haiku Trash.
    Job trash;
    trash.action = Action::Trash;
    trash.sources = {path};
    trash.expectedSources = copy.expectedSources;
    const auto retained = Run(trash,{});
    Require(retained.completed == 1 && retained.errors.empty(),
            "Copy published; check original and Trash: "+path+
            (retained.errors.empty() ? "" : ": "+retained.errors.front()));
    results.push_back("Moved: "+row.source);
  }
}
}
