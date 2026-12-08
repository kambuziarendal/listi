// SPDX-License-Identifier: MIT
#pragma once
#include "BackgroundCopyClose.h"
#include "Common.h"
#include "DeferredReconnect.h"
#include "FileActionHistory.h"
#include "RestartRename.h"
#include "JobReportStore.h"
#include "LiveVolumeJobs.h"
#include "OperationQueueOrder.h"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
namespace Listi { enum class CopyRule; struct CopyRetry; class DeferredCopy; }
class BView;
class BGroupView;
class BMessageRunner;
constexpr uint32 kOpenGuidanceDismissed = 'ogad';
constexpr uint32 kRestoreCopyOwner = 'rcow', kOpenCopyDestination = 'ocdt';
class OperationQueue {
public:
  explicit OperationQueue(BMessenger main);
  ~OperationQueue();
  int64 Enqueue(const Listi::Job &);
  void DeferCopy(Listi::Job);
  void MountsChanged();
  int64 EnqueueRetry(const Listi::CopyRetry &);
  void TakeRestartUndo();
  void SaveRestartUndo();
  bool CanUndoFileAction();
  bool CanRedoFileAction();
  std::string FileHistoryLabel(bool redo, bool *partial = nullptr, int64 *step = nullptr);
  int64 EnqueueFileUndo(int64 expectedStep = 0);
  int64 EnqueueFileRedo(int64 expectedStep = 0);
  bool CanUndoBulkRename();
  int64 EnqueueBulkRenameUndo();
  void SetCompact(bool);
  void SetSeparateWindow(bool);
  void SetPopupFeedback(bool);
  bool SetOwnerBackgrounded(bool);
  Listi::CloseWork WorkForWindowClose();
  void Show(bool reviewSaved = false);
  void ShowDecision(int64 request);
  void Collapse();
  void ErrorInfo(const char *, const char *caption = nullptr);
  void OpenGuidance(const char *, int64 request, const char *caption = nullptr);
  BView *TakeAttentionView();
  void SetCorrectableRename(int64 operation);
  bool OffersRenameCorrection(int64 operation) const;
  bool HasUnreadReceipt(int64 row) const;
  void DismissOpenGuidance(int64 request);
  bool ErrorDismissed(int64 operation, const char *path = "") const;
  BView *View();
  void Start();
  // Critical state is retained until the owning UI consumes it. Notifications are
  // only wakeups; a lost message must not strand a clipboard lease.
  std::vector<BMessage> TakeEvents(bool copyCompletionSound = false);
  void PresentEvent(BMessage &);
  int64 PendingDecision(std::string *jobLabel = nullptr);
  std::vector<Listi::LiveVolumeJob> LiveVolumeJobs();
  bool SelectLiveVolumeJob(int64 operation);
  bool Busy() const { return count.load() > 0; }
  bool Pause(int64 operation);
  bool CancelOperation(int64 operation);
  bool CancelWaiting(int64 operation);
  Listi::QueueReorder ReorderWaitingCopy(int64 operation, Listi::QueuePosition);
  struct JobReport {
    std::string summary;
    std::shared_ptr<const Listi::JobReportStore> details;
    std::string savedPath;
  };
  static constexpr size_t kFinishedReportLimit = 24;
  // The most recently finished reports, until cleared or the window closes.
  std::shared_ptr<const JobReport> Report(int64 operation);
  void ForgetReports(const std::vector<int64> &presented);
  // With an ID, cancel all only if that job is still running.
  bool Cancel(int64 expectedOperation = 0);
  bool Answer(Listi::Decision, int64 request);

private:
  friend class ProgressView;
  void PreviewCopyRule(int64 request, Listi::CopyRule);
  bool ApplyCopyRule(int64 request, int64 preview, bool keepBoth);
  int64 previewSerial = 0;
  std::shared_ptr<Listi::CopyRulePreview> rulePreview;
  bool canPreview = false;
  void NotifyErrorDismissed(int64 operation, const char *path);
  struct RowNames {
    std::string brief, full;
  };
  struct QueuedJob {
    int64 operation = 0;
    Listi::Job job;
    std::optional<struct stat> retryRevision;
    std::shared_ptr<Listi::DeferredCopy> deferred;
    Listi::HistoryDirection direction = Listi::HistoryDirection::Forward;
    Listi::DeferredReconnect reconnect;
    std::shared_ptr<const RowNames> displayName;
    int32_t destinationResource = -1;
  };
  int64 EnqueueLocked(const Listi::Job &, std::optional<struct stat> retry = {},
                      std::shared_ptr<Listi::DeferredCopy> deferred = {},
                      Listi::HistoryDirection direction = Listi::HistoryDirection::Forward);
  int64 EnqueueHistory(Listi::HistoryDirection, int64 expectedStep = 0, bool bulkOnly = false);
  void CheckDeferred();
  bool checkMounts = false, watchingMounts = false;
  void Loop();
  void Publish(const BMessage &);
  void Finish(BMessage &, std::shared_ptr<Listi::JobReportStore>,
              std::shared_ptr<Listi::JobReportStore> liveOnlyDetails = {});
  bool CancelOne(int64 operation, bool waitingOnly);
  void PublishCancelled(const QueuedJob &);
  bool Proceed(bigtime_t *waiting = nullptr);
  Listi::Decision Ask(const std::string &, const Listi::CopyConflict * = nullptr,
                      const std::string *fatDestination = nullptr,
                      bool skipOnly = false, bool ftpName = false, const std::string *moveAttribute = nullptr);
  void RefreshAttention();
  void RefreshFeedback();
  void CloseFeedback();
  BMessenger feedback;
  int64 feedbackSerial = 0, feedbackFloor = 0;
  bool popupFeedback = false;
  BGroupView *dock, *attentionRow;
  class WrappedLabel *attentionText;
  class BButton *attentionOpen, *attentionDismiss, *attentionCorrect;
  int64 correctableRename = 0;
  class ProgressView *view;
  class OperationWindow *popup = nullptr;
  bool compact = false;
  BMessenger main, display;
  std::thread thread;
  std::mutex mutex;
  std::condition_variable changed;
  std::deque<QueuedJob> jobs;
  Listi::FileActionHistory fileHistory;
  Listi::RestartRename restartUndo;
  std::vector<BMessage> events;
  std::deque<std::pair<int64, std::shared_ptr<const JobReport>>> reports;
  std::unique_ptr<BMessageRunner> eventTimer;
  std::atomic<int> count{0};
  bool paused = false, cancel = false, stopping = false;
  int answer = -1;
  int64 conflictSerial = 0, operationSerial = 0;
  int64 runningOperation = 0;
  int32_t runningDestinationResource = -1;
  std::string runningDestination;
  std::shared_ptr<const RowNames> runningName;
  bool allowKeepBoth = false, askingFat = false, askingFtpName = false, separateOnly = false;
  bool offerBackup = false, confirmBackup = false;
  bool awaitingAnswer = false;
};
