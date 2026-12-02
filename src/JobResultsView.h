// SPDX-License-Identifier: MIT
#pragma once
#include <GroupView.h>
#include "OperationQueue.h"
#include "CopyReportHistory.h"
#include "CopyRate.h"
#include <map>
#include <string>
class OperationQueue;
class BPopUpMenu;
class BMenuItem;
class BButton;
class BMenuField;
class BTextView;
class BStringView;
class CopyRateGraph;

namespace Listi {
std::string TimestampedActivity(const std::string &line);
}

// UI selection is independent of the job currently using the worker.
class JobResultsView : public BGroupView {
public:
  explicit JobResultsView(OperationQueue *);
  void Accepted(int64 id, const char *title, bool deferred = false, const char *destination = "");
  void UpdateRate(int64 id, const BMessage &);
  void Started(int64 id);
  bool Unfinished(int64 id) const;
  void AwaitReconnect(int64 id) { SetState(id, "Waiting for reconnect", true); }
  void Finished(const BMessage &event);
  void ShowNotice(const std::string &line);
  void AttachedToWindow() override;
  void MessageReceived(BMessage *) override;

private:
  struct Row {
    BMenuItem *item;
    std::string title;
    bool waiting;
    bool finished;
    std::string rateDestination;
    Listi::CopyRateHistory rates;
  };
  void SetState(int64 id, const char *state, bool waiting);
  void Display();
  void DisplayRate();
  BGroupView *ratePanel;
  BStringView *destinationLabel, *rateLabel;
  CopyRateGraph *rateGraph;
  void ClearFinished();
  void LoadSaved();
  void PreviewRetry();
  std::shared_ptr<const OperationQueue::JobReport> Report(int64);
  std::map<int64, std::shared_ptr<const OperationQueue::JobReport>> saved;
  std::vector<Listi::CopyRetry> candidates;
  int64 nextSavedId = -1, previewSerial = 0;
  BButton *loadSaved, *previewRetry, *confirmRetry, *cancelRetry;
  BMenuField *retryField;
  BPopUpMenu *retryNames;
  void PrependActivity(const std::string &line);
  OperationQueue *queue;
  BPopUpMenu *jobs;
  BButton *previous, *next, *cancelWaiting, *clear, *receipt;
  BTextView *text;
  std::map<int64, Row> rows;
  std::string activity;
  int64 selected = 0;
  size_t first = 0;
};
