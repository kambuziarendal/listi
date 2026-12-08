// SPDX-License-Identifier: MIT
#include "Pane.h"
#include "FileDetails.h"
#include "FolderSize.h"
#include "ReadWorker.h"
#include "UnavailableVolume.h"
#include "VirtualFile.h"
#include <Messenger.h>
#include <mutex>

struct FolderTotalsScan {
  std::atomic_bool cancel{false};
  std::mutex lock;
  FolderTotals totals;
  bool valid = false;
};

namespace {
class TotalsReader : public Listi::ReadWorker {
  BMessenger target;
  const std::string path;
  const struct stat identity;
  const int64 request;
  std::shared_ptr<FolderTotalsScan> scan;

public:
  TotalsReader(Pane &pane, const struct stat &folder, int64 id,
               const std::shared_ptr<FolderTotalsScan> &state)
      : ReadWorker("folder totals"), target(&pane), path(pane.Path()),
        identity(folder), request(id), scan(state) {}

  void MessageReceived(BMessage *message) override {
    if (message->what != kCalculateFolderTotals) {
      ReadWorker::MessageReceived(message);
      return;
    }
    try {
      auto result = Listi::MeasureFolderSize(path, identity, scan->cancel);
      FolderTotals totals;
      for (const auto &entry : result.entries) {
        if (scan->cancel.load()) return;
        if (entry.directory && !entry.Partial())
          totals.emplace(std::make_pair(entry.device, entry.node), entry.subtreeBytes);
      }
      std::lock_guard<std::mutex> guard(scan->lock);
      scan->totals = std::move(totals);
      scan->valid = !result.rootChanged && !result.cancelled &&
                    (!result.Partial() || !result.entries.empty());
    } catch (const std::exception &) {
      // No incomplete result is promoted to a measured total.
    }
    if (!scan->cancel.load()) {
      BMessage done(kFolderTotalsReady);
      done.AddInt64("request", request);
      target.SendMessage(&done);
    }
  }
};
}

void Pane::StopFolderTotalsReader() {
  if (totalsScan) totalsScan->cancel.store(true);
  Listi::RetireReadWorker(totalsReader);
  totalsScan.reset();
}

void Pane::ClearFolderTotals() {
  StopFolderTotalsReader();
  list->SetFolderTotals(nullptr);
}

void Pane::CalculateFolderTotals(const struct stat &folder) {
  if (mode != 0 || !locationValid || scanning || directoryRefreshPending ||
      mediaReadSuspended || IsSearchList() || path[0] != '/' ||
      Listi::IsVirtual(path.String()) || Listi::InterruptedVolumes().Contains(path.String()) ||
      folderIdentity.first != folder.st_dev || folderIdentity.second != folder.st_ino)
    return;
  ClearFolderTotals();
  totalsScan = std::make_shared<FolderTotalsScan>();
  totalsReader = new TotalsReader(*this, folder, ++totalsRequest, totalsScan);
  if (!Listi::StartReadWorker(totalsReader) ||
      totalsReader->PostMessage(kCalculateFolderTotals) != B_OK) {
    ClearFolderTotals();
    SetStatus("Folder totals could not be started.");
    return;
  }
  SetStatus("Calculating logical folder totals...");
}

void Pane::FolderTotalsReady(int64 request) {
  if (!totalsScan || request != totalsRequest) return;
  auto scan = std::move(totalsScan);
  Listi::RetireReadWorker(totalsReader);
  if (mode != 0 || !locationValid || scanning || directoryRefreshPending) return;
  std::lock_guard<std::mutex> guard(scan->lock);
  if (!scan->valid) {
    SetStatus("Could not measure this folder. Refresh and try again.");
    return;
  }
  CancelSelectionGesture();
  list->SetFolderTotals(&scan->totals);
  SendSelection();
  SetStatus("Folder totals in bytes. Unknown means the scan was incomplete.");
}
