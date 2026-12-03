// SPDX-License-Identifier: MIT
#include "WindowScripting.h"

#include "OperationQueue.h"
#include "Pane.h"
#include "UnavailableVolume.h"
#include <sys/stat.h>
#include <Message.h>
#include <PropertyInfo.h>
#include <cstring>

namespace Listi {
namespace {
// Keep the dispatch identifiers in the order of the published suite.
enum Property { WorkspaceValue, SourcePath, DestinationPath, PathReady, Busy, SourceSelection, DestinationSelection, Unknown };

property_info kProperties[] = {
    {"Workspace", {B_GET_PROPERTY, 0}, {B_DIRECT_SPECIFIER, 0},
     "Current workspace", 0},
    {"SourcePath", {B_GET_PROPERTY, B_SET_PROPERTY, 0}, {B_DIRECT_SPECIFIER, 0},
     "Source directory", 0},
    {"DestinationPath", {B_GET_PROPERTY, B_SET_PROPERTY, 0},
     {B_DIRECT_SPECIFIER, 0}, "Destination directory", 0},
    {"PathReady", {B_GET_PROPERTY, 0}, {B_DIRECT_SPECIFIER, 0},
     "Both directory scans complete", 0},
    {"Busy", {B_GET_PROPERTY, 0}, {B_DIRECT_SPECIFIER, 0},
     "Operations are queued or running", 0},
    {"SourceSelection", {B_COUNT_PROPERTIES, B_GET_PROPERTY, 0},
     {B_DIRECT_SPECIFIER, B_INDEX_SPECIFIER, 0}, "Count selection or get one selected local path by index", 0},
    {"DestinationSelection", {B_COUNT_PROPERTIES, B_GET_PROPERTY, 0},
     {B_DIRECT_SPECIFIER, B_INDEX_SPECIFIER, 0}, "Count opposite selection or get one selected local path by index", 0},
    {nullptr}};
static_assert(sizeof(kProperties) / sizeof(kProperties[0]) == Unknown + 1);

Property FindProperty(const char *name) {
  for (int i = 0; i < Unknown; ++i) {
    if (std::strcmp(kProperties[i].name, name) == 0)
      return static_cast<Property>(i);
  }
  return Unknown;
}

status_t SelectionReply(uint32 command, int32 form, const BMessage &specifier,
                        const Pane &pane, bool filesVisible, BMessage &reply) {
  int32 index = -1;
  if (command == B_GET_PROPERTY) {
    if (form != B_INDEX_SPECIFIER) return B_BAD_SCRIPT_SYNTAX;
    const status_t status = specifier.FindInt32("index", &index);
    if (status != B_OK) return status;
    if (index < 0) return B_BAD_INDEX;
  } else if (command != B_COUNT_PROPERTIES || form != B_DIRECT_SPECIFIER)
    return B_BAD_SCRIPT_SYNTAX;
  if (!filesVisible || pane.SelectionRevision() < 0 || pane.ExportModel().searchRowsStale)
    return B_NOT_ALLOWED;

  int32 count = 0;
  for (const auto *row : pane.DisplayedRows()) {
    if (row->parent || !pane.ExportModel().IsSelected(row->path)) continue;
    if (count++ != index) continue;
    if (row->unmountedDisk || row->path.empty() || row->path.front() != '/')
      return B_NOT_SUPPORTED;
    if (InterruptedVolumes().ContainsDevice(row->device) || InterruptedVolumes().ContainsResolved(row->path))
      return B_DEV_NOT_READY;
    struct stat actual;
    if (row->device < 0 || row->node < 0 || lstat(row->path.c_str(), &actual) != 0 ||
        actual.st_dev != row->device || int64(actual.st_ino) != row->node)
      return B_ENTRY_NOT_FOUND;
    return reply.AddString("result", row->path.c_str());
  }
  return command == B_COUNT_PROPERTIES ? reply.AddInt32("result", count) : B_BAD_INDEX;
}

status_t ReplyToProperty(const BMessage &message, Property property,
                         Workspace workspace, Pane &source, Pane &destination,
                         const OperationQueue &queue, BMessage &reply) {
  if (property == SourcePath || property == DestinationPath) {
    Pane &pane = property == SourcePath ? source : destination;
    if (message.what == B_SET_PROPERTY) {
      const char *value;
      if (message.FindString("data", &value) != B_OK)
        return B_BAD_VALUE;
      pane.Navigate(value);
    }
    reply.AddString("result", pane.Path());
    return B_OK;
  }

  if (message.what == B_SET_PROPERTY)
    return B_NOT_ALLOWED;

  switch (property) {
  case WorkspaceValue:
    reply.AddString("result", WorkspaceName(workspace));
    break;
  case PathReady:
    reply.AddBool("result", !source.IsScanning() && !destination.IsScanning());
    break;
  case Busy:
    reply.AddBool("result", queue.Busy());
    break;
  default:
    break;
  }
  return B_OK;
}
}

void AddWindowScriptingSuite(BMessage &message) {
  BPropertyInfo info(kProperties);
  message.AddString("suites", "suite/vnd.Kambuzi-Lister");
  message.AddFlat("messages", &info);
}

bool IsWindowScriptProperty(const char *name) {
  return FindProperty(name) != Unknown;
}

bool HandleWindowScript(BMessage &message, Workspace workspace, Pane &source,
                        Pane &destination, const OperationQueue &queue, bool sourceFiles, bool destinationFiles) {

  int32 index, what;
  BMessage specifier;
  const char *name;
  if (message.GetCurrentSpecifier(&index, &specifier, &what, &name) != B_OK)
    return false;
  const auto property = FindProperty(name);
  if (property == Unknown)
    return false;

  BMessage reply(B_REPLY);
  if (property == SourceSelection || property == DestinationSelection) {
    const bool active = property == SourceSelection;
    const status_t error = SelectionReply(message.what, what, specifier, active ? source : destination,
                                          active ? sourceFiles : destinationFiles, reply);
    if (error != B_OK) reply.what = B_MESSAGE_NOT_UNDERSTOOD; // hey must exit nonzero.
    reply.AddInt32("error", error);
  } else {
    if (message.what != B_GET_PROPERTY && message.what != B_SET_PROPERTY) return false;
    reply.AddInt32("error", ReplyToProperty(message, property, workspace, source,
                                            destination, queue, reply));
  }
  message.SendReply(&reply);
  return true;
}
}
