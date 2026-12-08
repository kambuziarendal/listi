// SPDX-License-Identifier: MIT
#pragma once

#include <Message.h>
#include <atomic>
#include <memory>
#include <string>

class BView;

namespace Listi {
inline constexpr uint32 kFolderHistory = 'fhst', kPreviewHistory = 'fhpv',
    kOpenSavedFolderHistory = 'fhop';
BView *CreateHistoryPreview(const char *source, int32 pane);
void OpenFolderHistory(const char *source);
void OpenSavedFolderHistory();
bool FolderHistoryBusy();

class HistoryStore {
public:
  HistoryStore(const std::string &source, const std::string &folder);
  explicit HistoryStore(const std::string &folder);
  ~HistoryStore();
  const std::string &SourcePath() const;
  BMessage Points() const;
  void SetProtected(const std::string &point, bool protect) const;
  int32 CleanUp(const BMessage &reviewed) const;
  BMessage Browse(const std::string &point) const;
  std::string ReadSavedFile(const std::string &point, const std::string &relative, size_t limit) const;
  std::string ReadCurrentFile(const std::string &relative, size_t limit) const;
  void Save(const std::atomic_bool &cancel) const;
  // Returns false when the newest saved tree is identical.
  bool SaveAutomatically(const std::atomic_bool &cancel,
                         const BMessage &approvedFolders) const;
  BMessage FolderIdentity() const;
  void Restore(const std::string &point, const std::string &destination,
               const std::atomic_bool &cancel, const std::string &selectedFile = {}) const;
private:
  bool SaveInternal(const std::atomic_bool &cancel, bool automatic) const;
  struct State;
  std::unique_ptr<State> state;
};
}
