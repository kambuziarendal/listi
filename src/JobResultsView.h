// SPDX-License-Identifier: MIT
#pragma once
#include <GroupView.h>
#include <map>
#include <string>
class OperationQueue;
class BButton;
class BListView;
class BStringItem;
class BTextView;
namespace Listi {
std::string TimestampedActivity(const std::string &line);
}

// Each queue belongs to a single browser. A local job ID follows the same row
// from Waiting through its final receipt; negative IDs identify non-job events.
class JobResultsView : public BGroupView {
public:
  explicit JobResultsView(OperationQueue *);
  ~JobResultsView() override;
  void Accepted(int64 id, const char *title);
  void Started(int64 id);
  void Finished(const BMessage &event);
  int64 AddActivity(const std::string &entry, int64 operation,
                    const std::string &details, const std::string &caption);
  bool HasActivity() const { return !rows.empty(); }
  void SetDetached(bool detached);
  void ShowRecent();
  void ShowReceipt(int64 id);
  void AttachedToWindow() override;
  void MessageReceived(BMessage *) override;

private:
  struct Row {
    BStringItem *item;
    std::string title, receipt, notes;
    bool recent, waiting;
  };
  void Label(Row &, const std::string &);
  void Select(int64 id);
  void Display();
  void ClearFinished();
  void Remove(int64 id);
  OperationQueue *queue;
  BListView *active, *recent;
  BGroupView *activeGroup, *recentGroup, *detailGroup;
  BButton *previous, *next, *cancelWaiting, *clear, *close;
  BTextView *text;
  std::map<int64, Row> rows;
  int64 selected = 0, nextNotice = -1;
  size_t first = 0;
};
