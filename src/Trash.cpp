// SPDX-License-Identifier: MIT
#include "Trash.h"
#include "NamespaceOutcome.h"
#include "VirtualFile.h"
#include "FileOperation.h"
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Node.h>
#include <Path.h>
#include <String.h>
#include <Volume.h>
#include <fs_attr.h>
#include <fs_info.h>
#include <cerrno>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <sys/stat.h>

namespace Listi {
namespace {
// Tracker's on-disk restoration attribute, not a private API dependency.
const char *kOriginalPath = "_trk/original_path";
void Require(status_t status, const std::string &path) {
  if (status != B_OK)
    throw std::runtime_error(path + ": " + strerror(status));
}
bool Within(const std::string &path, const std::string &parent) {
  return path == parent ||
         path.compare(0, parent.size() + 1, parent + "/") == 0;
}
std::string EntryPath(BEntry &entry) {
  BPath path;
  Require(entry.GetPath(&path), "Resolve path");
  return path.Path();
}
} // namespace
std::string TrashDirectory(const std::string &path, bool create) {
  BEntry entry(path.c_str(), false);
  struct stat st;
  Require(entry.GetStat(&st), path);
  BVolume volume(st.st_dev);
  Require(volume.InitCheck(), path);
  if (!volume.IsPersistent() || volume.IsReadOnly() || !volume.KnowsAttr())
    throw std::runtime_error(
        path +
        ": this volume has no supported writable Trash. Nothing was deleted. "
        "To transfer the item and keep the original, use Copy instead.");
  // Ask for the native location without creating it. A creation failure
  // (even ENOENT) does not establish that Trash is unsupported.
  char trash[B_PATH_NAME_LENGTH];
  const status_t lookup = find_directory(B_TRASH_DIRECTORY, volume.Device(),
                                         false, trash, sizeof(trash));
  if (lookup == B_ENTRY_NOT_FOUND) {
    fs_info info{};
    if (fs_stat_dev(volume.Device(), &info) != 0)
      Require(errno, path);
    // Haiku mounts ext4 using its ext2 driver.
    const bool ext = strcmp(info.fsh_name, "ext2") == 0 ||
                     strcmp(info.fsh_name, "ext3") == 0 ||
                     strcmp(info.fsh_name, "ext4") == 0;
    if (ext &&
        !(info.flags & B_FS_IS_READONLY)) {
      BDirectory root;
      Require(volume.GetRootDirectory(&root), path);
      throw TrashUnsupported(path + ": Haiku has no Trash on this ext4 volume. "
                             "Nothing was deleted. Use Delete permanently only "
                             "if you do not need to restore the item.");
    }
  }
  Require(lookup, path + " (locating Trash)");
  if (create)
    Require(find_directory(B_TRASH_DIRECTORY, volume.Device(), true, trash,
                           sizeof(trash)), path + " (opening Trash)");
  return trash;
}
namespace {
std::string CheckedTrash(const std::string &original, bool create) {
  std::string trash = TrashDirectory(original, create);
  if (Within(original, trash) || Within(trash, original))
    throw std::runtime_error(original + ": cannot trash the Trash folder, its "
                                        "ancestors or an already trashed entry.");
  return trash;
}
// Tracker stores the original path on the inode, not on each directory entry.
struct stat CheckTrashLinks(const BStatable &entry, const std::string &path) {
  struct stat st;
  Require(entry.GetStat(&st), path);
  if (!S_ISDIR(st.st_mode) && st.st_nlink > 1)
    throw std::runtime_error(path + ": hard links share one Trash restore path; entry left in place.");
  return st;
}
void CheckIdentity(BEntry &entry, const NodeIdentity &expected) {
  node_ref actual;
  Require(entry.GetNodeRef(&actual), "Check source identity");
  if (actual.device != expected.device || actual.node != expected.inode)
    throw std::runtime_error("Selected entry changed; operation stopped.");
}

struct RestoreAttribute {
  type_code type;
  std::string bytes;
};

// Preserve the actual bytes, not a BString interpretation of a possibly
// noncanonical Tracker attribute. Only a confirmed missing key means absence.
std::optional<RestoreAttribute> ReadRestoreAttribute(BNode &node,
                                                     const std::string &path) {
  attr_info info;
  status_t status = node.GetAttrInfo(kOriginalPath, &info);
  if (status == B_ENTRY_NOT_FOUND)
    return std::nullopt;
  Require(status, path + " (reading previous Trash restore path)");
  if (info.size <= 0 || info.size > B_PATH_NAME_LENGTH)
    throw std::runtime_error(path + ": unexpected Trash restore path size; left unchanged.");
  RestoreAttribute attribute{info.type, std::string(info.size, '\0')};
  if (node.ReadAttr(kOriginalPath, info.type, 0, attribute.bytes.data(),
                    attribute.bytes.size()) != info.size)
    throw std::runtime_error(path + ": could not read the entire previous Trash restore path; left unchanged.");
  return attribute;
}

status_t WriteRestoreAttribute(BNode &node, type_code type,
                               const char *bytes, size_t size) {
  const auto written = node.WriteAttr(kOriginalPath, type, 0, bytes, size);
  if (written < 0)
    return written;
  return size_t(written) == size ? B_OK : B_IO_ERROR;
}
}
void CheckTrashSource(const std::string &path, const NodeIdentity *expected,
                      bool create) {
  BEntry entry(path.c_str(), false);
  Require(entry.InitCheck(), path);
  if (expected)
    CheckIdentity(entry, *expected);
  const auto st = CheckTrashLinks(entry, path);
  if (S_ISDIR(st.st_mode)) {
    BDirectory directory(&entry);
    Require(directory.InitCheck(), path);
    if (directory.IsRootDirectory())
      throw std::runtime_error(path + ": mounted volumes cannot be moved to Trash.");
  }
  CheckedTrash(EntryPath(entry), create);
}
std::string MoveToTrash(const std::string &path, const NodeIdentity *expected) {
  return MoveToTrash(path, expected, nullptr);
}
std::string MoveToTrash(const std::string &path, const NodeIdentity *expected, bool *locationUnconfirmed) {
  BEntry entry(path.c_str(), false);
  Require(entry.InitCheck(), path);
  if (expected)
    CheckIdentity(entry, *expected);
  CheckTrashLinks(entry, path);
  const std::string original = EntryPath(entry);
  const std::string trash = CheckedTrash(original, true);
  BDirectory directory(trash.c_str());
  Require(directory.InitCheck(), trash);
  BNode node(&entry);
  Require(node.InitCheck(), original);
  node_ref identity, trashIdentity;
  Require(node.GetNodeRef(&identity), original);
  Require(directory.GetNodeRef(&trashIdentity), trash);
  if (trashIdentity.device != identity.device)
    throw std::runtime_error(original + ": Trash is not on the source volume.");
  if (expected && (identity.device != expected->device ||
                   identity.node != expected->inode))
    throw std::runtime_error(original + ": source changed; not moved to Trash.");
  const auto previous = ReadRestoreAttribute(node, original);
  CheckTrashLinks(node, original);
  std::string name;
  try {
    Require(WriteRestoreAttribute(node, B_STRING_TYPE, original.c_str(),
                                  original.size() + 1), original + " (saving Trash restore path)");
    // MoveTo(false) checks for a conflict before renaming. Haiku does not
    // provide an atomic no-replace or identity-conditional rename.
    status_t status = B_FILE_EXISTS;
    for (unsigned n = 0; n < 10000 && status == B_FILE_EXISTS; n++) {
      name = n == 0 ? Leaf(original) : Leaf(original) + " (" + std::to_string(n) + ")";
      if (name.size() >= B_FILE_NAME_LENGTH)
        name = "trashed-" + std::to_string(identity.node) + "-" + std::to_string(n);
      if (expected)
        CheckIdentity(entry, *expected);
      status = entry.MoveTo(&directory, name.c_str(), false);
      if (locationUnconfirmed)
        *locationUnconfirmed = status == B_OK || (status != B_FILE_EXISTS && NamespaceOutcomeUncertain(status));
    }
    Require(status, original);
  } catch (const std::exception &failure) {
    const status_t restored = previous
        ? WriteRestoreAttribute(node, previous->type, previous->bytes.data(), previous->bytes.size())
        : node.RemoveAttr(kOriginalPath);
    if (restored != B_OK && (previous || restored != B_ENTRY_NOT_FOUND))
      throw std::runtime_error(std::string(failure.what()) +
          "; could not restore the previous Tracker restore path: " + strerror(restored) +
          ". Trash metadata may have changed.");
    throw;
  }
  if (expected)
    CheckIdentity(entry, *expected);
  return Join(trash, name);
}
namespace {
std::string ReadOriginalPath(BNode &node, const std::string &path, const std::string &trash) {
  BString original;
  Require(node.ReadAttrString(kOriginalPath, &original), path);
  std::string target = original.String();
  if (target.empty() || target[0] != '/' || Leaf(target).empty() ||
      Leaf(target) == "." || Leaf(target) == ".." || Within(target, trash))
    throw std::runtime_error(
        path + ": invalid original path; entry retained in Trash.");
  return target;
}
}
std::string OriginalTrashPath(const std::string &path, const NodeIdentity &expected) {
  BEntry entry(path.c_str(), false);
  CheckIdentity(entry, expected);
  BNode node(&entry);
  BEntry parent;
  Require(entry.GetParent(&parent), path);
  auto trash = TrashDirectory(path, false);
  if (EntryPath(parent) != trash)
    throw std::runtime_error("Not a top-level Trash entry");
  return ReadOriginalPath(node, path, trash);
}
RestoreTarget CaptureRestoreTarget(const std::string &path, const NodeIdentity &expected) {
  RestoreTarget target;
  target.path = OriginalTrashPath(path, expected);
  BDirectory parent(ParentLocation(target.path).c_str());
  Require(parent.InitCheck(), target.path + " (original folder must exist)");
  node_ref identity;
  Require(parent.GetNodeRef(&identity), target.path);
  target.parent = {identity.device, identity.node};
  return target;
}
std::string RestoreFromTrash(const std::string &path, std::string *warning,
                             const NodeIdentity *expected,
                             const RestoreTarget *confirmedTarget) {
  BEntry entry(path.c_str(), false);
  if (expected)
    CheckIdentity(entry, *expected);
  std::string current = EntryPath(entry);
  std::string trash = TrashDirectory(current, false);
  BEntry parent;
  Require(entry.GetParent(&parent), current);
  if (EntryPath(parent) != trash)
    throw std::runtime_error(path +
                             ": select a top-level entry in Trash to restore.");
  BNode node(&entry);
  node_ref identity;
  Require(node.GetNodeRef(&identity), current);
  const NodeIdentity opened{identity.device, identity.node};
  if (expected && (opened.device != expected->device ||
                   opened.inode != expected->inode))
    throw std::runtime_error(current + ": selected entry changed; not restored.");
  auto target = ReadOriginalPath(node, current, trash);
  if (confirmedTarget && target != confirmedTarget->path)
    throw std::runtime_error(path + ": restore destination changed; select Restore again.");
  const auto parentPath = ParentLocation(target);
  BDirectory destination(parentPath.c_str());
  Require(destination.InitCheck(),
          parentPath + " (original folder must exist)");
  // A former parent may now be a symlink into Trash. Check the opened
  // directory, not just the spelling saved by Tracker.
  BEntry resolvedParent;
  Require(destination.GetEntry(&resolvedParent), parentPath);
  if (Within(EntryPath(resolvedParent), trash))
    throw std::runtime_error(
        path + ": original folder now points into Trash; entry retained.");
  node_ref destinationIdentity;
  Require(destination.GetNodeRef(&destinationIdentity), parentPath);
  if (confirmedTarget && (destinationIdentity.device != confirmedTarget->parent.device ||
                          destinationIdentity.node != confirmedTarget->parent.inode))
    throw std::runtime_error(path + ": original folder was replaced; retained in Trash. Select Restore again.");
  if (destinationIdentity.device != identity.device)
    throw std::runtime_error(path + ": original folder is now on another volume.");
  // No intentional replacement or recursive merge. The same check/rename
  // race described for Trash still applies.
  CheckIdentity(entry, opened);
  CheckTrashLinks(node, current);
  Require(entry.MoveTo(&destination, Leaf(target).c_str(), false), target);
  const auto status = node.RemoveAttr(kOriginalPath);
  if (status != B_OK) {
    const auto message = target + " (restored, but could not clear Trash metadata)";
    if (!warning)
      Require(status, message);
    else
      *warning = message + ": " + strerror(status);
  }
  return target;
}
} // namespace Listi
