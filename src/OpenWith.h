// SPDX-License-Identifier: MIT
#pragma once
#include "SelectionDocument.h"
#include <Message.h>
#include <Entry.h>
#include <File.h>
#include <string>
#include <vector>
#include <sys/stat.h>
namespace Listi {
struct OpenApplication {
  std::string path, name, signature;
  struct stat identity {};
};
constexpr uint32 kSendSelection = 'usnd';
BMessage ConfigureSelectionAction(const std::string &label, const std::string &path,
                                  const BMessage &previous);
void SendSelection(const BMessage &config, const std::vector<SelectionDocument> &files);
struct OpenTypeInfo {
  std::string mime, description, preferred;
  std::string filePreferred, typePreferred;
  bool inferred = false;
  bool CanSetTypeDefault() const;
  std::vector<OpenApplication> applications;
};
bool SameMimeName(const std::string &, const std::string &);
OpenApplication InspectApplication(const std::string &path);
// One local regular file. Neither discovery nor opening writes associations.
class OpenWithSession {
public:
  explicit OpenWithSession(const std::string &path);
  OpenTypeInfo Inspect();
  void Validate();
  void Launch(const OpenApplication &application);
  bool LaunchPreferredText(const entry_ref &requested,
                           const struct stat &before);
  void SetTypeDefault(const OpenApplication &application,
                      const std::string &displayedType);

private:
  std::string path;
  BFile file;
  struct stat identity {};
  entry_ref ref;
};
}
void OpenWithFile(const std::string &path);
bool OpenWithAllowQuit();
