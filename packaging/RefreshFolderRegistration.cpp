// SPDX-License-Identifier: MIT
#include "../include/listi/BuildStamp.h"
LISTI_STAMP(listi_binary_build_v1, "RefreshFolderRegistration");

#include <DataIO.h>
#include <FindDirectory.h>
#include <fs_attr.h>
#include <Message.h>
#include <MimeType.h>
#include <Node.h>
#include <Path.h>
#include <String.h>

#include <RegistrarDefs.h>
#include <RosterPrivate.h>

#include <cstdio>
#include <cstring>
#include <memory>
#include <new>
#include <strings.h>

namespace {
constexpr char kListi[] = "application/x-vnd.Listi";
constexpr char kFolder[] = "application/x-vnd.Be-directory";

status_t FolderListsListi(const BMimeType &folder, bool &listed) {
  BMessage apps;
  status_t status = folder.GetSupportingApps(&apps);
  if (status != B_OK)
    return status;

  int32 directCount;
  status = apps.FindInt32("be:sub", &directCount);
  if (status != B_OK)
    return status;
  listed = false;
  for (int32 index = 0; index < directCount; ++index) {
    const char *signature;
    status = apps.FindString("applications", index, &signature);
    if (status != B_OK)
      return status;
    if (strcasecmp(signature, kListi) == 0) {
      listed = true;
      break;
    }
  }
  return B_OK;
}

status_t PublishSupportedTypes(const BMessage &types) {
  // Haiku's BMimeType::SetSupportedTypes() can omit the "types" payload.
  // Send the same registrar request here with the payload attached.
  using namespace BPrivate;
  BMessage request(B_REG_MIME_SET_PARAM);
  status_t status = request.AddString("type", kListi);
  if (status == B_OK)
    status = request.AddInt32("which", B_REG_MIME_SUPPORTED_TYPES);
  if (status == B_OK)
    status = request.AddMessage("types", &types);
  if (status == B_OK)
    status = request.AddBool("full sync", false);
  if (status != B_OK)
    return status;

  BMessage reply;
  status = BRoster::Private().SendTo(&request, &reply, true);
  if (status != B_OK)
    return status;
  if (reply.what != B_REG_RESULT)
    return B_BAD_REPLY;
  int32 result;
  status = reply.FindInt32("result", &result);
  return status == B_OK ? result : status;
}

// Read the first MIME entry in Haiku's DatabaseLocation order. A writable
// entry shadows the entire packaged node, not just its individual attributes.
status_t ReadEffectiveTypes(BMessage &types) {
  const directory_which locations[] = {
      B_USER_SETTINGS_DIRECTORY, B_USER_NONPACKAGED_DATA_DIRECTORY,
      B_USER_DATA_DIRECTORY, B_SYSTEM_NONPACKAGED_DATA_DIRECTORY,
      B_SYSTEM_DATA_DIRECTORY};
  BString relative("mime_db/");
  relative << BString(kListi).ToLower();
  for (directory_which location : locations) {
    BPath path;
    status_t status = find_directory(location, &path);
    if (status != B_OK)
      return status;
    status = path.Append(relative.String());
    if (status != B_OK)
      return status;
    BNode node(path.Path());
    attr_info info;
    status = node.InitCheck();
    if (status == B_ENTRY_NOT_FOUND)
      continue;
    if (status != B_OK)
      return status;
    status = node.GetAttrInfo("META:TYPE", &info);
    if (status == B_ENTRY_NOT_FOUND)
      continue;
    if (status != B_OK)
      return status;
    status = node.GetAttrInfo("META:FILE_TYPES", &info);
    if (status != B_OK)
      return status;
    if (info.type != B_MESSAGE_TYPE || info.size <= 0)
      return B_BAD_DATA;
    std::unique_ptr<char[]> bytes(new (std::nothrow) char[info.size]);
    if (!bytes)
      return B_NO_MEMORY;
    ssize_t count = node.ReadAttr("META:FILE_TYPES", B_MESSAGE_TYPE, 0,
                                  bytes.get(), info.size);
    if (count != info.size)
      return count < 0 ? static_cast<status_t>(count) : B_IO_ERROR;
    BMemoryIO buffer(bytes.get(), count);
    return types.Unflatten(&buffer);
  }
  return B_ENTRY_NOT_FOUND;
}

status_t RefreshFolderRegistration() {
  BMimeType folder(kFolder);
  bool listed;
  status_t status = FolderListsListi(folder, listed);
  if (status != B_OK || listed)
    return status;

  BMessage types;
  // GetSupportedTypes() changes the message header and adds a "type" field.
  // Read the effective attribute itself to preserve custom lists verbatim.
  status = ReadEffectiveTypes(types);
  if (status != B_OK)
    return status;

  const char *type;
  bool supportsFolder = false;
  for (int32 index = 0; types.FindString("types", index, &type) == B_OK; ++index) {
    if (strcasecmp(type, kFolder) == 0)
      supportsFolder = true;
  }
  if (!supportsFolder)
    return B_OK;

  // The registrar setter installs unknown types and makes the caller their
  // preferred app. Only replay the effective list if no type needs installing.
  for (int32 index = 0; types.FindString("types", index, &type) == B_OK; ++index) {
    if (!BMimeType(type).IsInstalled())
      return B_ENTRY_NOT_FOUND;
  }
  status = PublishSupportedTypes(types);
  if (status != B_OK)
    return status;

  status = FolderListsListi(folder, listed);
  if (status != B_OK)
    return status;
  return listed ? B_OK : B_NAME_NOT_FOUND;
}
} // namespace

int main() {
  const status_t status = RefreshFolderRegistration();
  if (status == B_OK)
    return 0;
  std::fprintf(stderr, "Listi: cannot refresh Folder registration: %s\n",
               std::strerror(status));
  return 1;
}
