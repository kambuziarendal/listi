// SPDX-License-Identifier: MIT
#include "OpenWith.h"
#include <AppFileInfo.h>
#include <MimeType.h>
#include <NodeInfo.h>
#include <Path.h>
#include <Roster.h>
#include <algorithm>
#include <cstring>
#include <set>
#include <OS.h>
#include <strings.h>
#include <stdexcept>
namespace Listi {
namespace {
void Require(status_t status, const char *context) {
  if (status != B_OK)
    throw std::runtime_error(std::string(context) + ": " + strerror(status));
}
bool SameFileData(const struct stat &a, const struct stat &b) {
  return a.st_dev == b.st_dev && a.st_ino == b.st_ino &&
         a.st_mode == b.st_mode && a.st_size == b.st_size &&
         a.st_mtim.tv_sec == b.st_mtim.tv_sec &&
         a.st_mtim.tv_nsec == b.st_mtim.tv_nsec;
}
bool Same(const struct stat &a, const struct stat &b) {
  return SameFileData(a, b) && a.st_ctim.tv_sec == b.st_ctim.tv_sec &&
         a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
}
void LocalFile(const std::string &path, struct stat &info) {
  if (path.empty() || path[0] != '/' || lstat(path.c_str(), &info) != 0 ||
      !S_ISREG(info.st_mode))
    throw std::runtime_error(
        "Choose one local regular file. Copy remote entries locally; open link targets directly.");
}
}
// Native MIME types and application signatures are case-insensitive even when
// the preferred application attribute preserves the spelling supplied by its writer.
bool SameMimeName(const std::string &a, const std::string &b) {
  return strcasecmp(a.c_str(), b.c_str()) == 0;
}
OpenApplication InspectApplication(const std::string &path) {
  OpenApplication app;
  // Resolve an application symlink, but record the actual executable identity.
  BEntry entry(path.c_str(), true);
  BPath resolved;
  Require(entry.GetPath(&resolved), "Find application");
  app.path = resolved.Path();
  LocalFile(app.path, app.identity);
  if (!(app.identity.st_mode & 0111))
    throw std::runtime_error(
        "The selected file is not an executable application.");
  BFile executable(app.path.c_str(), B_READ_ONLY);
  Require(executable.InitCheck(), "Read application");
  char signature[B_MIME_TYPE_LENGTH] = {};
  BAppFileInfo info(&executable);
  Require(info.GetSignature(signature), "Read native application signature");
  if (!BMimeType::IsValid(signature) ||
      SameMimeName(signature, "application/x-vnd.Kambuzi-Lister"))
    throw std::runtime_error(
        "Choose another native application, not Listi itself.");
  uint32 flags = 0;
  Require(info.GetAppFlags(&flags), "Read application flags");
  if (flags & B_ARGV_ONLY)
    throw std::runtime_error(
        "This application does not accept native file references.");
  app.signature = signature;
  app.name = resolved.Leaf();
  struct stat actual {};
  Require(executable.GetStat(&actual), "Check application");
  if (!Same(app.identity, actual))
    throw std::runtime_error(
        "Application changed while reading it. Choose it again.");
  return app;
}
namespace {
std::string AppStamp(const OpenApplication &app) {
  BFile executable(app.path.c_str(), B_READ_ONLY);
  unsigned char magic[4];
  if (executable.ReadAt(0, magic, sizeof(magic)) != sizeof(magic) ||
      memcmp(magic, "\x7f" "ELF", sizeof(magic)) != 0)
    throw std::runtime_error("Choose a native executable, not a script or document.");
  const auto &s = app.identity;
  return app.signature + ":" + std::to_string(s.st_dev) + ":" + std::to_string(s.st_ino) +
         ":" + std::to_string(s.st_size) + ":" + std::to_string(s.st_ctim.tv_sec) +
         ":" + std::to_string(s.st_ctim.tv_nsec);
}
}

BMessage ConfigureSelectionAction(const std::string &label, const std::string &path,
                                  const BMessage &previous) {
  if (label.empty() && path.empty()) return BMessage();
  if (label.find_first_not_of(" ") == label.npos || label.size() > 80 ||
      std::any_of(label.begin(), label.end(), [](unsigned char c){return c < 32 || c == 127;}))
    throw std::runtime_error("Use a button name of 1 to 80 bytes without control characters.");
  if (path.empty() || path.front() != '/')
    throw std::runtime_error("Enter the full path to a native application.");
  BMessage result(previous);
  if (path != previous.GetString("path", "")) {
    const auto app = InspectApplication(path);
    Require(result.SetString("path", app.path.c_str()), "Store selection action");
    Require(result.SetString("stamp", AppStamp(app).c_str()), "Store selection action");
  }
  Require(result.SetString("label", label.c_str()), "Store selection action");
  if (!result.HasInt64("id")) Require(result.SetInt64("id", real_time_clock_usecs()), "Store selection action");
  return result;
}

void SendSelection(const BMessage &config, const std::vector<SelectionDocument> &files) {
  if (!config.HasInt64("id") || files.empty())
    throw std::runtime_error("Select local regular files in the active file panel.");
  const auto app = InspectApplication(config.GetString("path", ""));
  if (AppStamp(app) != config.GetString("stamp", ""))
    throw std::runtime_error("The configured application changed. Remove and configure it again.");
  BMessage refs(B_REFS_RECEIVED);
  std::vector<struct stat> snapshots;
  for (const auto &file : files) {
    const auto info = file.Inspect();
    const auto &path = file.path;
    entry_ref ref;
    Require(get_ref_for_path(path.c_str(), &ref), "Find selected file");
    Require(refs.AddRef("refs", &ref), "Prepare file references");
    snapshots.push_back(info);
  }
  entry_ref target;
  Require(get_ref_for_path(app.path.c_str(), &target), "Find application");
  for (size_t i = 0; i < files.size(); ++i) {
    auto now = files[i].Inspect();
    if (!Same(now, snapshots[i])) throw std::runtime_error("Selected file changed: " + files[i].path);
  }
  if (AppStamp(InspectApplication(app.path)) != AppStamp(app))
    throw std::runtime_error("Application changed before launch.");
  app_info running;
  if (be_roster->GetAppInfo(app.signature.c_str(), &running) == B_OK && running.ref != target)
    throw std::runtime_error("Another installation of the selected application is running.");
  const auto status = be_roster->Launch(&target, &refs);
  if (status != B_ALREADY_RUNNING) Require(status, "Send files to application");
}

OpenWithSession::OpenWithSession(const std::string &p) : path(p) {
  LocalFile(path, identity);
  Require(file.SetTo(path.c_str(), B_READ_ONLY), "Read selected file");
  Require(get_ref_for_path(path.c_str(), &ref), "Find selected file");
  Validate();
}
void OpenWithSession::Validate() {
  struct stat current {
  }, pinned{};
  LocalFile(path, current);
  Require(file.GetStat(&pinned), "Check selected file");
  if (!Same(identity, current) || !Same(identity, pinned))
    throw std::runtime_error(
        "The selected file changed or moved. Close this dialog and select it again.");
  entry_ref currentRef;
  Require(get_ref_for_path(path.c_str(), &currentRef),
          "Check selected location");
  if (currentRef != ref)
    throw std::runtime_error(
        "The selected location changed. Select the file again.");
}
bool OpenTypeInfo::CanSetTypeDefault() const {
  return BMimeType::IsValid(mime.c_str()) && mime.find('/') != std::string::npos &&
         mime.find('*') == std::string::npos &&
         strcasecmp(mime.c_str(), "application/octet-stream") != 0;
}
namespace {
OpenTypeInfo ReadType(BFile &file, const entry_ref &ref, bool inferGeneric = false) {
  OpenTypeInfo result;
  char type[B_MIME_TYPE_LENGTH] = {}, preferred[B_MIME_TYPE_LENGTH] = {};
  BNodeInfo info(&file);
  if (info.GetType(type) == B_OK && BMimeType::IsValid(type) &&
      !(inferGeneric && SameMimeName(type, "application/octet-stream")))
    result.mime = type;
  else {
    BMimeType guess;
    if (BMimeType::GuessMimeType(&ref, &guess) == B_OK && guess.IsValid())
      result.mime = guess.Type();
    else
      result.mime = "application/octet-stream";
    result.inferred = true;
  }
  BMimeType mime(result.mime.c_str());
  char description[B_MIME_TYPE_LENGTH] = {};
  if (mime.GetShortDescription(description) == B_OK)
    result.description = description;
  if (info.GetPreferredApp(preferred) == B_OK)
    result.filePreferred = preferred;
  if (mime.GetPreferredApp(preferred) == B_OK)
    result.typePreferred = preferred;
  result.preferred = result.filePreferred.empty() ? result.typePreferred : result.filePreferred;
  return result;
}
void ValidateApplication(const OpenApplication &app) {
  const auto current = InspectApplication(app.path);
  if (!Same(app.identity, current.identity) || !SameMimeName(app.signature, current.signature))
    throw std::runtime_error(
        "The application changed. Close this dialog and choose it again.");
}
}
OpenTypeInfo OpenWithSession::Inspect() {
  Validate();
  OpenTypeInfo result = ReadType(file, ref);
  BMimeType mime(result.mime.c_str());
  BMessage supporting;
  mime.GetSupportingApps(&supporting);
  std::set<std::string> paths;
  auto add = [&](const char *signature) {
    entry_ref application;
    if (!signature || !*signature ||
        be_roster->FindApp(signature, &application) != B_OK)
      return;
    BPath location(&application);
    if (location.InitCheck() != B_OK)
      return;
    try {
      auto candidate = InspectApplication(location.Path());
      if (SameMimeName(candidate.signature, signature) &&
          paths.insert(candidate.path).second)
        result.applications.push_back(std::move(candidate));
    } catch (const std::exception
                 &) { /* Stale database entries are not launchable choices. */
    }
  };
  add(result.preferred.c_str());
  add(result.typePreferred.c_str());
  const char *signature = nullptr;
  for (int32 i = 0;
       i < 512 && supporting.FindString("applications", i, &signature) == B_OK;
       ++i)
    add(signature);
  std::stable_sort(result.applications.begin(), result.applications.end(),
                   [&](const auto &a, const auto &b) {
                     bool ap = SameMimeName(a.signature, result.preferred),
                          bp = SameMimeName(b.signature, result.preferred);
                     return ap != bp ? ap : a.name < b.name;
                   });
  Validate();
  return result;
}
void OpenWithSession::Launch(const OpenApplication &application) {
  ValidateApplication(application);
  entry_ref appRef;
  Require(get_ref_for_path(application.path.c_str(), &appRef), "Find application");
  BMessage refs(B_REFS_RECEIVED);
  Require(refs.AddRef("refs", &ref), "Prepare file reference");
  Validate();
  status_t status = be_roster->Launch(&appRef, &refs);
  if (status != B_OK && status != B_ALREADY_RUNNING)
    Require(status, "Open file with application");
}
bool OpenWithSession::LaunchPreferredText(const entry_ref &requested,
                                          const struct stat &before) {
  Validate();
  // BRoster may have set BEOS:TYPE during its initial open. That changes
  // ctime on BFS but not the entry, mode, size or modification time. Use
  // the current association below; Validate still guards the pinned session.
  if (ref != requested || !SameFileData(identity, before))
    throw std::runtime_error("The selected file changed. Select it again.");
  // FAT can synthesize application/octet-stream for an extensionless file.
  // Only the refused document-open path treats this placeholder as unknown;
  // the reference and the bytes below must independently identify text.
  const auto type = ReadType(file, ref, true);
  if (strncasecmp(type.mime.c_str(), "text/", 5) != 0)
    return false;

  // Sniff bytes, not a filename. A .txt suffix or a stale text attribute is
  // not sufficient evidence to hand arbitrary data to an editor.
  char bytes[8192];
  const auto length = std::min<off_t>(sizeof(bytes), identity.st_size);
  const auto read = file.ReadAt(0, bytes, length);
  if (read < 0 || read != length)
    throw std::runtime_error("Could not read the document to check its type.");
  if (!length && type.inferred)
    return false;
  if (length) {
    BMimeType content;
    if ((length >= 2 && bytes[0] == '#' && bytes[1] == '!') ||
        std::any_of(bytes, bytes + length,
                    [](unsigned char c) {
                      return c == 127 || (c < 32 && c != '\t' && c != '\n' &&
                                          c != '\r' && c != '\f');
                    }) ||
        BMimeType::GuessMimeType(bytes, length, &content) != B_OK ||
        !content.IsValid() || strncasecmp(content.Type(), "text/", 5) != 0)
      return false;
  }

  // A normal Haiku text/plain installation may assign the editor on "text"
  // rather than "text/plain". Never substitute another supporting app when
  // the selected file or MIME type names an unavailable handler.
  auto preferred = type.preferred;
  if (preferred.empty()) {
    BMimeType mime(type.mime.c_str()), parent;
    char signature[B_MIME_TYPE_LENGTH] = {};
    if (mime.GetSupertype(&parent) == B_OK &&
        parent.GetPreferredApp(signature) == B_OK)
      preferred = signature;
  }
  if (preferred.empty())
    throw std::runtime_error(
        "No application is assigned to this text document.");
  entry_ref handler;
  Require(be_roster->FindApp(preferred.c_str(), &handler),
          "Find the assigned document application");
  BPath applicationPath(&handler);
  Require(applicationPath.InitCheck(),
          "Resolve the assigned document application");
  const auto application = InspectApplication(applicationPath.Path());
  if (!SameMimeName(application.signature, preferred))
    throw std::runtime_error(
        "The assigned document application is unavailable.");
  Launch(application);
  return true;
}
void OpenWithSession::SetTypeDefault(const OpenApplication &application,
                                     const std::string &displayedType) {
  ValidateApplication(application);
  Validate();
  const auto type = ReadType(file, ref);
  if (!SameMimeName(type.mime, displayedType) || !type.CanSetTypeDefault())
    throw std::runtime_error(
        "No specific matching file type. Close and reopen the dialog, or use Open once.");
  // Haiku records a signature, not an executable path. Do not promise to
  // select a particular installation if the roster would open a different one.
  entry_ref resolved, chosen;
  Require(get_ref_for_path(application.path.c_str(), &chosen), "Find selected application");
  if (be_roster->FindApp(application.signature.c_str(), &resolved) != B_OK || resolved != chosen)
    throw std::runtime_error(
        "Haiku cannot resolve this application as selected. Use Open once, or choose a registered installation.");
  BMimeType mime(type.mime.c_str());
  Require(mime.SetPreferredApp(application.signature.c_str()), "Set Haiku file type default");
}
}
