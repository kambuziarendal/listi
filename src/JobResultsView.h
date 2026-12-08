// SPDX-License-Identifier: MIT
#pragma once
#include <GroupView.h>
#include "OperationQueue.h"
#include "CopyReportHistory.h"
#include "CopyRate.h"
#include <map>
#include <string>
class OperationQueue;
class BButton;
class BMenuField;
class BPopUpMenu;
class BMenuItem;
class BStringView;
class CopyRateGraph;
class BListView;
class BStringItem;
class BTextView;
class BTextControl;
namespace Listi {
std::string TimestampedActivity(const std::string &line);
}

// Each queue belongs to a single browser. A local job ID follows the same row
// from Waiting through its final receipt; negative IDs identify non-job events.
class JobResultsView : public BGroupView {
public:
  JobResultsView(OperationQueue *, BMessenger browser);
  ~JobResultsView() override;
  void Accepted(int64 id, const char *title, bool deferred = false,
                const char *destination = "", bool canReorder = false);
  void SetQueueOrder(const std::vector<int64> &);
  void UpdateRate(int64 id, const BMessage &);
  bool Unfinished(int64 id) const;
  void AwaitReconnect(int64 id);
  void ReconnectQueued(int64 id, const BMessage &);
  void Started(int64 id);
  void Finished(const BMessage &event);
  int64 AddActivity(const std::string &entry, int64 operation,
                    const std::string &details, const std::string &caption);
  bool HasActivity() const { return !rows.empty(); }
  void SetDetached(bool detached);
  void ShowRecent();
  void LoadSaved();
  void ShowReceipt(int64 id);
  void AttachedToWindow() override;
  void MessageReceived(BMessage *) override;

private:
  struct Row {
    BStringItem *item;
    std::string title, receipt, notes;
    bool recent, waiting;
    std::string rateDestination;
    Listi::CopyRateHistory rates;
    BMenuItem *pickerItem = nullptr;
    bool canReorder = false;
    std::optional<BMessage> openDestination;
  };
  void FindRecent();
  BTextControl *activityQuery;
  BStringView *searchStatus;
  void DisplayRate();
  BGroupView *ratePanel;
  BMessenger browser;
  BButton *destinationLink;
  BStringView *destinationLabel, *rateLabel;
  CopyRateGraph *rateGraph;
  void PreviewRemainder();
  void ClearRemainderFiles();
  void UpdateRemainderSelection();
  BListView *remainderFiles;
  BView *remainderScroll;
  void PreviewRetry();
  std::shared_ptr<const OperationQueue::JobReport> Report(int64);
  std::map<int64, std::shared_ptr<const OperationQueue::JobReport>> saved;
  std::vector<Listi::CopyRetry> candidates;
  int64 previewSerial = 0;
  BButton *reviewRemainder;
  BButton *loadSaved, *previewRetry, *confirmRetry, *cancelRetry;
  BMenuField *retryField;
  BPopUpMenu *retryNames;
  BPopUpMenu *jobs;
  BButton *receipt;
  void ShowNotice(const std::string &);
  void IndexJob(int64, Row&);
  void Label(Row &, const std::string &);
  void Select(int64 id);
  void Display();
  void ClearFinished();
  void Remove(int64 id);
  OperationQueue *queue;
  BListView *active, *recent;
  BGroupView *activeGroup, *recentGroup, *detailGroup;
  BMenuField *queueOrder;
  BMenuItem *moveFront, *moveBack;
  BButton *previous, *next, *cancelWaiting, *clear, *close;
  BTextView *text;
  std::map<int64, Row> rows;
  int64 selected = 0, nextNotice = -1;
  size_t first = 0;
};
