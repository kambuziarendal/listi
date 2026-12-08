// SPDX-License-Identifier: MIT
#include "ArchiveJobs.h"
#include "FolderCompare.h"
#include "ComparisonBaseline.h"
#include "ComparedCopyJob.h"
#include <filesystem>
#include "Sha256.h"
#include "UnavailableVolume.h"
#include <Application.h>
#include <Button.h>
#include <TextControl.h>
#include <string_view>
#include <thread>
#include <system_error>
#include <CheckBox.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <Directory.h>
#include <Entry.h>
#include <Path.h>
#include <Window.h>
#include <TextView.h>
#include <cerrno>
#include <dirent.h>
#include <fstream>
#include <iostream>
#include <sys/stat.h>
#include <unistd.h>
using namespace Listi;
static std::string deniedFolder;
extern "C" DIR *__real_opendir(const char *);
extern "C" DIR *__wrap_opendir(const char *path) {
  if (path == deniedFolder) {
    errno = EACCES;
    return nullptr;
  }
  return __real_opendir(path);
}

namespace {
int checks = 0, failures = 0;
void check(bool ok, const std::string &s) {
  ++checks;
  failures += !ok;
  std::cout << (ok ? "PASS " : "FAIL ") << s << std::endl;
}
void put(const std::string &p, const std::string &s) {
  std::ofstream f(p, std::ios::binary);
  f << s;
}
std::string hash(const std::string &s, size_t block = 1) {
  Sha256 h;
  for (size_t i = 0; i < s.size(); i += block)
    h.Update(s.data() + i, std::min(block, s.size() - i));
  return h.Finish();
}
bool state(const CompareResult &r, const std::string &name, CompareState s) {
  for (auto &e : r.entries)
    if (e.relative == name)
      return e.state == s;
  return false;
}
bool RecoversFromLaunchFailure(const std::string &left, const std::string &right) {
  static bool failNext;
  failNext = true;
  auto *window = OpenFolderCompare(left, right, [](std::function<void()> run) {
    if (failNext) {
      failNext = false;
      throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
    }
    return std::thread(std::move(run));
  });
  BMessenger target(window);
  if (!window->Lock()) return false;
  BMessage compare('cmqu');
  window->MessageReceived(&compare);
  const auto *summary = dynamic_cast<BTextView *>(window->FindView("compare summary"));
  const auto *path = dynamic_cast<BTextControl *>(window->FindView("compare left"));
  const bool recovered = !failNext && !FolderCompareBusy() &&
      window->QuitRequested() && path && path->IsEnabled() && summary &&
      std::string(summary->Text()).find("Could not start comparison:") == 0;
  if (recovered) window->MessageReceived(&compare);
  window->Unlock();
  bool retried = false;
  for (int i = 0; recovered && i < 500 && !retried; ++i) {
    if (window->LockWithTimeout(20000) == B_OK) {
      retried = !FolderCompareBusy() && path->IsEnabled() &&
          std::string(summary->Text()).find("Names and sizes match.") != std::string::npos;
      window->Unlock();
    }
    if (!retried) snooze(10000);
  }
  target.SendMessage(B_QUIT_REQUESTED);
  return recovered && retried;
}
bool NumericSizeOrder(const std::string &left,
                      const std::string &right) {
  BWindow *window = OpenFolderCompare(left, right);
  if (!window)
    return false;
  BMessenger target(window);
  target.SendMessage('cmqu');
  bool sorted = false, requested = false;
  for (int i = 0; i < 250 && !sorted; ++i) {
    if (window->LockWithTimeout(20000) == B_OK) {
      auto list = dynamic_cast<BColumnListView *>(window->FindView("folder comparison results"));
      if (list && list->CountRows() == 2) {
        if (!requested) {
          for (int32 col = 0; col < list->CountColumns(); ++col) {
            auto *column = list->ColumnAt(col);
            BString title;
            column->GetColumnName(&title);
            if (title == "Left bytes") list->SetSortColumn(column, false, true);
          }
          requested = true;
        }
        const auto first = static_cast<BStringField *>(list->RowAt(0)->GetField(2));
        const auto last = static_cast<BStringField *>(list->RowAt(1)->GetField(2));
        sorted = std::string(first->String()) == "2" &&
                 std::string(last->String()) == "10";
      }
      window->Unlock();
    }
    snooze(10000);
  }
  target.SendMessage(B_QUIT_REQUESTED);
  return sorted;
}
bool SyncDisjointFolders(const std::string &root, bool populated) {
  const auto prefix = root + (populated ? "/populated-sync" : "/sync");
  const auto left = prefix + "-left", right = prefix + "-right";
  if (mkdir(left.c_str(), 0700) || mkdir(right.c_str(), 0700)) return false;
  if (populated) {
    put(left + "/seed", "prior");
    put(right + "/seed", "prior");
  }
  put(left + "/a", "left");
  put(right + "/b", "right");
  put(left + "/c", "late-race source");
  CompareRequest request{left, right, true};
  SaveComparisonBaseline(CompareFolders(request));
  ComparisonHistory before;
  const auto plan = CompareWithBaseline(request, before);
  const auto rows = PreviewFolderSync(plan, before);
  if (rows.size() != 3 || !rows[0].leftToRight || rows[0].rightToLeft ||
      rows[1].leftToRight || !rows[1].rightToLeft || !rows[2].leftToRight) return false;
  put(right + "/c", "late-race owner");
  const auto receipt = ApplyFolderSync(plan, before, rows, {SyncDirection::LeftToRight,
      SyncDirection::RightToLeft, SyncDirection::LeftToRight});
  if (receipt.find("2 confirmed file pair(s)") == receipt.npos) return false;
  const auto read = [](const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), {});
  };
  if (read(left + "/a") != "left" || read(right + "/a") != "left" ||
      read(left + "/b") != "right" || read(right + "/b") != "right" ||
      read(left + "/c") != "late-race source" || read(right + "/c") != "late-race owner")
    return false;
  ComparisonHistory after;
  const auto updated = CompareWithBaseline(request, after);
  return updated.complete && after.labels.size() == (populated ? 4u : 3u) &&
         (!populated || std::string(after.labels[3]) == "No content change") && after.version != before.version &&
         std::string(after.labels[0]) == "No content change" &&
         std::string(after.labels[1]) == "No content change" &&
         std::string(after.labels[2]) == "No baseline for this file pair";
}

bool PartialUpdateKeepsBaseline(const std::string &root) {
  const auto left = root + "/update-left", right = root + "/update-right";
  if (mkdir(left.c_str(), 0700) || mkdir(right.c_str(), 0700)) return false;
  put(left + "/pair", "prior");
  put(right + "/pair", "prior");
  CompareRequest request{left, right, true};
  SaveComparisonBaseline(CompareFolders(request));
  put(left + "/pair", "new bytes");
  ComparisonHistory history;
  const auto plan = CompareWithBaseline(request, history);
  if (history.updateRows != std::vector<size_t>{0}) return false;
  bool called = false;
  try {
    ApplyComparisonUpdate(plan, 0, history.version, [&]() -> std::string {
      called = true;
      throw std::runtime_error("unconfirmed publication");
    });
    return false;
  } catch (const std::runtime_error &error) {
    if (!called || std::string(error.what()) != "unconfirmed publication") return false;
  }
  ComparisonHistory after;
  CompareWithBaseline(request, after);
  if (history.version != after.version || history.updateRows != after.updateRows) return false;
  // Cancel a real transfer while its visible backup is being prepared.
  // The file operation is allowed to leave recovery evidence, not to advance
  // the pair. Only exercise this additional branch on a supported mount.
  if (CanUpdateComparedFile(plan, 0)) {
    bool sawBackup = false;
    TransferControl stop;
    stop.proceed = [&] {
      for (const auto &item : std::filesystem::directory_iterator(right)) {
        if (item.path().filename().string().find("Listi backup-") == 0)
          sawBackup = true;
      }
      return !sawBackup;
    };
    try {
      ApplyComparisonUpdate(plan, 0, history.version, [&]() -> std::string {
        const auto outcome = UpdateComparedFile(plan, 0, stop);
        if (!outcome.completed && (outcome.cancelled || !outcome.errors.empty()))
          throw std::runtime_error("transfer stopped");
        return "unexpected delivery";
      });
      return false;
    } catch (const std::runtime_error &error) {
      if (!sawBackup || std::string(error.what()) != "transfer stopped") return false;
    }
    std::ifstream original(right + "/pair");
    std::string bytes;
    std::getline(original, bytes);
    CompareWithBaseline(request, after);
    if (bytes != "prior" || after.version != history.version || after.updateRows.empty()) return false;
    std::cout << "PASS real cancelled transfer after backup creation retained target and prior baseline" << std::endl;
  }
  // A different window deliberately saves this newer snapshot.
  SaveComparisonBaseline(plan, history.version);
  called = false;
  try {
    ApplyComparisonUpdate(plan, 0, history.version, [&] { called = true; return "unexpected"; });
    return false;
  } catch (const std::runtime_error &) {
    return !called;
  }
}
bool HistoryRowsAndConflictFilter(const std::string &left, const std::string &right) {
  const std::map<std::string, std::string> labels = {
      {"conflict", "Conflict: both changed and contents differ"}, {"one", "Only left content changed"},
      {"two", "Only right content changed"}, {"match", "Both changed; contents now match"},
      {"missing-left", "Missing on left; right content unchanged"},
      {"missing-right", "Missing on right; left content changed"},
      {"same", "No content change"}, {"new", "No baseline for this file pair"},
      {"copyable", "No baseline for this file pair"}};
  for (const auto &row : labels) {
    if (row.first == "new" || row.first == "copyable") continue;
    put(left + "/" + row.first, "base");
    put(right + "/" + row.first, "base");
  }
  SaveComparisonBaseline(CompareFolders({left, right, true}));
  for (const char *name : {"conflict", "match", "one", "new"}) put(left + "/" + name, "left");
  for (const char *name : {"conflict", "two", "new"}) put(right + "/" + name, "right");
  put(right + "/match", "left");
  put(left + "/missing-right", "changed survivor");
  put(left + "/copyable", "source only");
  if (unlink((left + "/missing-left").c_str()) || unlink((right + "/missing-right").c_str()))
    return false;
  auto window = OpenFolderCompare(left, right);
  if (!window) return false;
  BMessenger target(window);
  if (window->Lock()) {
    static_cast<BCheckBox *>(window->FindView("compare show matches"))->SetValue(B_CONTROL_ON);
    window->Unlock();
  }
  target.SendMessage('cmha');
  bool shown = false;
  enum { CheckHistory, SelectCopy, CheckConflicts, CheckRestored } phase = CheckHistory;
  for (int i = 0; i < 250 && !shown; ++i) {
    if (window->LockWithTimeout(20000) == B_OK) {
      auto *list = static_cast<BColumnListView *>(window->FindView("folder comparison results"));
      auto *filter = static_cast<BCheckBox *>(window->FindView("compare conflicts only"));
      auto *copy = static_cast<BButton *>(window->FindView("copy selected candidates"));
      auto *summary = static_cast<BTextView *>(window->FindView("compare summary"));
      if (phase == CheckHistory && filter->IsEnabled() &&
          list->CountRows() == int32(labels.size()) && !list->CurrentSelection()) {
        std::map<std::string, std::string> actual;
        bool missingPlansReviewed = true;
        BRow *copyable = nullptr;
        for (int32 j = 0; j < list->CountRows(); ++j) {
          auto *row = list->RowAt(j);
          const auto *name = dynamic_cast<const BStringField *>(row->GetField(0));
          const auto *history = dynamic_cast<const BStringField *>(row->GetField(5));
          if (name && history) actual.emplace(name->String(), history->String());
          if (name && std::string_view(name->String()) == "copyable")
            copyable = row;
          if (name && std::string_view(name->String()).find("missing-") == 0) {
            const auto *plan = dynamic_cast<const BStringField *>(row->GetField(4));
            missingPlansReviewed &= plan &&
                std::string_view(plan->String()) == ComparePlanLabel(ComparePlan::Review);
          }
        }
        if (missingPlansReviewed && actual == labels && copyable) {
          list->SetFocusRow(copyable, true);
          window->PostMessage('cmse');
          phase = SelectCopy;
        }
      } else if (phase == SelectCopy && copy->IsEnabled()) {
        filter->SetValue(B_CONTROL_ON);
        filter->Invoke();
        phase = CheckConflicts;
      } else if (phase == CheckConflicts && list->CountRows() == 1) {
        const auto *name = dynamic_cast<const BStringField *>(list->RowAt(0)->GetField(0));
        if (name && std::string_view(name->String()) == "conflict" &&
            std::string_view(summary->Text()).find("Showing 1 of 1 two-sided conflicts.") != std::string_view::npos &&
            !list->CurrentSelection() && !list->FocusRow() && !copy->IsEnabled()) {
          filter->SetValue(B_CONTROL_OFF);
          filter->Invoke();
          phase = CheckRestored;
        }
      } else if (phase == CheckRestored && list->CountRows() == int32(labels.size())) {
        shown = !list->CurrentSelection() && !list->FocusRow() && !copy->IsEnabled() &&
                access((right + "/copyable").c_str(), F_OK) != 0;
      }
      window->Unlock();
    }
    snooze(10000);
  }
  target.SendMessage(B_QUIT_REQUESTED);
  return shown;
}
bool ShowsIncompletePath(const std::string &left,
                         const std::string &right, const std::string &blocked) {
  BWindow *window = OpenFolderCompare(left, right);
  if (!window)
    return false;
  BMessenger target(window);
  target.SendMessage('cmha');
  bool incomplete = false;
  std::string text;
  const auto deadline = system_time() + 10000000;
  while (system_time() < deadline && !incomplete) {
    if (window->LockWithTimeout(20000) == B_OK) {
      auto summary = dynamic_cast<BTextView *>(window->FindView("compare summary"));
      text = summary ? summary->Text() : "(missing summary view)";
      incomplete = text.find("Incomplete:") != std::string::npos &&
                   text.find(blocked) != std::string::npos &&
                   text.find("No copy candidates confirmed.") != std::string::npos &&
                   text.find("No differences found") == std::string::npos &&
                   !static_cast<BButton *>(window->FindView("copy selected candidates"))->IsEnabled();
      window->Unlock();
    }
    snooze(10000);
  }
  target.SendMessage(B_QUIT_REQUESTED);
  if (!incomplete)
    std::cerr << "Expected incomplete status for " << blocked
              << "; final window summary: " << text << std::endl;
  return incomplete;
}
bool FilterResetsFocusedRow(const std::string &left,
                            const std::string &right) {
  BWindow *window = OpenFolderCompare(left, right);
  if (!window)
    return false;
  BMessenger target(window);
  target.SendMessage('cmqu');

  bool showMatches = false;
  bool passed = false;
  for (int i = 0; i < 250; ++i) {
    if (window->LockWithTimeout(20000) == B_OK) {
      auto rows = dynamic_cast<BColumnListView *>(
          window->FindView("folder comparison results"));
      auto matches = dynamic_cast<BCheckBox *>(
          window->FindView("compare show matches"));
      if (rows && matches && matches->IsEnabled()) {
        if (!showMatches && rows->CountRows() == 1) {
          auto difference = rows->RowAt(0);
          rows->SetFocusRow(difference, true);
          if (rows->FocusRow() == difference &&
              rows->CurrentSelection() == difference) {
            matches->SetValue(B_CONTROL_ON);
            matches->Invoke();
            showMatches = true;
          }
        } else if (showMatches && rows->CountRows() == 2) {
          passed = !rows->FocusRow() && !rows->CurrentSelection();
          window->Unlock();
          break;
        }
      }
      window->Unlock();
    }
    snooze(10000);
  }
  target.SendMessage(B_QUIT_REQUESTED);
  return passed;
}
bool InspectFromComparison(const std::string &left, const std::string &right, bool binary) {
  put(left + "/sample", binary ? std::string("A\0", 2) : "shared\nleft\n");
  put(right + "/sample", binary ? "A\xff!" : "shared\nright\n");
  auto *window = OpenFolderCompare(left, right);
  if (!window) return false;
  BMessenger target(window);
  target.SendMessage('cmqu');
  bool invoked = false, passed = false;
  for (int i = 0; i < 250 && !passed; ++i) {
    if (window->LockWithTimeout(20000) == B_OK) {
      auto *rows = static_cast<BColumnListView *>(window->FindView("folder comparison results"));
      auto *inspect = static_cast<BButton *>(window->FindView(binary ? "inspect byte difference"
                                                                     : "inspect text difference"));
      auto *detail = static_cast<BTextView *>(window->FindView("compare detail"));
      if (!invoked && rows->CountRows() == 1) {
        if (!inspect->IsEnabled()) {
          rows->SetFocusRow(rows->RowAt(0), true);
          window->PostMessage('cmse');
        } else {
          inspect->Invoke();
          invoked = true;
        }
      } else if (invoked && inspect->IsEnabled()) {
        const std::string_view text(detail->Text());
        passed = rows->CountRows() == 1 && (binary
            ? text.find("First byte difference at offset 1 (zero-based).") != text.npos &&
              text.find("Left: 0x00") != text.npos && text.find("Right: 0xFF") != text.npos
            : text.find("First text difference at line 2.") != text.npos &&
              text.find("Left: \"left\"") != text.npos && text.find("Right: \"right\"") != text.npos);
      }
      window->Unlock();
    }
    snooze(10000);
  }
  target.SendMessage(B_QUIT_REQUESTED);
  return passed;
}
void clean(const std::string &p) {
  BDirectory d(p.c_str());
  BEntry e;
  while (d.GetNextEntry(&e, false) == B_OK) {
    struct stat s;
    e.GetStat(&s);
    if (S_ISDIR(s.st_mode)) {
      BPath path;
      e.GetPath(&path);
      clean(path.Path());
    }
    e.Remove();
  }
  rmdir(p.c_str());
}
} // namespace
int main() {
  BApplication app("application/x-vnd.Listi-folder-compare-test");
  check(hash("") ==
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
        "SHA-256 empty FIPS vector");
  check(hash("abc") ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "SHA-256 abc streamed bytewise");
  check(hash("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 7) ==
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
        "SHA-256 two-block padding vector");
  check(hash(std::string(1000000, 'a'), 65536) ==
            "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0",
        "SHA-256 million-byte vector");
  char pattern[] = "/tmp/Listi-compare-XXXXXX";
  auto made = mkdtemp(pattern);
  if (!made)
    return 2;
  std::string root = made, l = root + "/left", r = root + "/right";
  mkdir(l.c_str(), 0700);
  mkdir(r.c_str(), 0700);
  try {
    check(RecoversFromLaunchFailure(l, r),
          "worker launch failure reports an error, permits close and retries successfully");
    put(l + "/a", std::string(10, 'a'));
    put(l + "/b", "bb");
    check(NumericSizeOrder(l, r),
          "comparison byte column sorts 2 before 10 and preserves exact displayed bytes");
    unlink((l + "/a").c_str());
    unlink((l + "/b").c_str());
    std::string historyLeft = root + "/history-left", historyRight = root + "/history-right";
    mkdir(historyLeft.c_str(), 0700);
    mkdir(historyRight.c_str(), 0700);
    check(SyncDisjointFolders(root, true), "Two new pairs extend a populated sync baseline and retain prior history");
    check(SyncDisjointFolders(root, false), "Two-sided sync creates only approved names and preserves a late claimant");
    check(PartialUpdateKeepsBaseline(root), "Unconfirmed update keeps the baseline; a stale approval cannot run");
    check(HistoryRowsAndConflictFilter(historyLeft, historyRight),
          "history identifies changed sides without selection; the conflict filter clears an old copy selection");
    put(l + "/single", "checked");
    put(r + "/single", "checked");
    auto boundary = CompareFolders({l + "/", r, true, 1});
    check(boundary.complete && boundary.verified == 1,
          "a one-entry limit admits one child, not just the root");
    put(l + "/overflow", "second child");
    check(!CompareFolders({l, r, false, 1}).complete,
          "an extra child still exceeds the configured limit");
    unlink((l + "/overflow").c_str());
    unlink((l + "/single").c_str());
    unlink((r + "/single").c_str());
    const auto blockedParent = root + "/blocked-parent";
    const auto blocked = blockedParent + "/unavailable";
    const auto peer = root + "/blocked-peer";
    mkdir(blockedParent.c_str(), 0700);
    mkdir(blocked.c_str(), 0700);
    mkdir(peer.c_str(), 0700);
    InterruptedVolumes().Block(blocked);
    check(ListFiles(blockedParent).empty(),
          "browsing still hides a registered unavailable child");
    const auto onlyBlocked = CompareFolders({blockedParent, peer, true});
    check(!onlyBlocked.complete && onlyBlocked.error.find(blocked) != std::string::npos,
          "SHA-256 comparison cannot mistake an omitted child for an empty folder");
    put(blockedParent + "/sibling", "identical");
    put(peer + "/sibling", "identical");
    const auto withSibling = CompareFolders({peer, blockedParent, true});
    check(!withSibling.complete && withSibling.error.find(blocked) != std::string::npos,
          "matching healthy siblings cannot hide an omitted child on the right");
    // A different window can still be open when a new comparison starts.
    auto *other = new BWindow(BRect(20, 20, 180, 100), "Other window",
                              B_TITLED_WINDOW, 0);
    other->Show();
    BMessenger otherWindow(other);
    check(ShowsIncompletePath(blockedParent, peer, blocked),
          "SHA-256 window reports incomplete and names the omitted directory");
    otherWindow.SendMessage(B_QUIT_REQUESTED);
    const auto blockedRoot = CompareFolders({blocked, peer, true});
    check(!blockedRoot.complete && blockedRoot.error.find(blocked) != std::string::npos,
          "a registered unavailable comparison root is reported by its exact path");
    symlink(r.c_str(), (root + "/folder-link").c_str());
    check(!CompareFolders({l, root + "/folder-link/", true}).complete,
          "a trailing slash cannot make a symbolic root a compared folder");

    for (auto &p : {l, r}) {
      mkdir((p + "/nested").c_str(), 0700);
      mkdir((p + "/empty").c_str(), 0700);
      put(p + "/nested/equal.txt", "same bytes");
      put(p + "/.hidden", "hidden");
      put(p + "/zero", "");
      put(p + "/same-size", "AAAA");
      put(p + "/size", "short");
    }
    put(r + "/same-size", "BBBB");
    put(r + "/size", "longer bytes");
    put(l + "/missing", "left only");
    put(r + "/extra", "right only");
    put(l + "/type", "file");
    mkdir((r + "/type").c_str(), 0700);
    auto quick = CompareFolders({l, r, false});
    check(quick.complete &&
              state(quick, "same-size", CompareState::SizeMatch) &&
              quick.verified == 0,
          "quick mode never claims byte equality from sizes");
    check(state(quick, "missing", CompareState::OnlyLeft) &&
              state(quick, "extra", CompareState::OnlyRight),
          "recursive relative names show missing and extra entries");
    check(state(quick, "size", CompareState::SizeDifferent) &&
              state(quick, "type", CompareState::TypeDifferent),
          "size and file-versus-directory mismatches are distinct");
    check(state(quick, "empty", CompareState::DirectoryMatch) &&
              state(quick, ".hidden", CompareState::SizeMatch),
          "empty directories and dotfiles included");
    auto deep = CompareFolders({l, r, true});
    check(deep.complete &&
              state(deep, "same-size", CompareState::ContentDifferent),
          "SHA-256 finds corruption with unchanged byte count");
    check(state(deep, "nested/equal.txt", CompareState::Verified) &&
              state(deep, "zero", CompareState::Verified) &&
              state(deep, ".hidden", CompareState::Verified),
          "recursive exact copies and empty files verified");
    check(deep.different == 5 && deep.verified == 3 && deep.unverified == 0,
          "summary counts differences without including directories as "
          "verified files");
    symlink("missing-target", (l + "/link").c_str());
    symlink("missing-target", (r + "/link").c_str());
    check(state(CompareFolders({l, r, true}), "link", CompareState::LinkMatch),
          "matching dangling symlinks compared without following");
    unlink((r + "/link").c_str());
    symlink("other-target", (r + "/link").c_str());
    check(state(CompareFolders({l, r, true}), "link",
                CompareState::LinkTargetDifferent),
          "different symlink target detected");
    mkfifo((l + "/pipe").c_str(), 0600);
    mkfifo((r + "/pipe").c_str(), 0600);
    auto special = CompareFolders({l, r, true});
    check(!special.complete && state(special, "pipe", CompareState::Unverified),
          "FIFO never blocks or claims successful comparison");
    unlink((r + "/pipe").c_str());
    put(r + "/pipe", "");
    auto mixed = CompareFolders({l, r, true});
    check(mixed.complete && state(mixed, "pipe", CompareState::TypeDifferent),
          "a local FIFO and a regular file are a known type difference");
    unlink((l + "/pipe").c_str());
    unlink((r + "/pipe").c_str());
    check(!CompareFolders({l, root + "/absent", true}).complete,
          "missing root cannot look like empty matching folder");
    deniedFolder = r + "/nested";
    check(
        !CompareFolders({l, r, true}).complete,
        "injected unreadable-folder error cannot produce complete comparison");
    deniedFolder.clear();
    check(!CompareFolders({l, r, true, 3}).complete,
          "entry limit reports incomplete rather than truncated success");
    TransferControl cancel;
    cancel.proceed = [] { return false; };
    auto stopped = CompareFolders({l, r, true}, cancel);
    check(stopped.cancelled && !stopped.complete,
          "cancelled comparison is explicitly incomplete");
    bool changed = false;
    TransferControl race;
    race.progress = [&](uint64_t) {
      if (!changed) {
        changed = true;
        put(l + "/new-during-read", "new");
      }
    };
    auto raced = CompareFolders({l, r, true}, race);
    check(changed && !raced.complete && !raced.error.empty(),
          "re-list catches new file created while checksums are read");
    unlink((l + "/new-during-read").c_str());
    changed = false;
    TransferControl overwrite;
    overwrite.progress = [&](uint64_t) {
      if (!changed) {
        changed = true;
        put(l + "/.hidden", "xxxxxx");
      }
    };
    auto overwritten = CompareFolders({l, r, true}, overwrite);
    check(changed && !overwritten.complete,
          "same-size source change during reading never passes verification");
    put(l + "/.hidden", "hidden");
    for (const auto &format : WritableArchiveFormats()) {
      const auto native = root + "/native-" + format.id;
      mkdir(native.c_str(), 0700);
      std::vector<std::string> sources;
      // ar stores flat files; CAB represents directories through member paths.
      const bool flat = format.id == "ar";
      const auto member = flat ? "file" : "sub/file";
      if (!flat)
        mkdir((native + "/sub").c_str(), 0700);
      put(native + "/" + member, "archive comparison");
      sources.push_back(native + (flat ? "/file" : "/sub"));
      if (!flat && format.id != "cab") {
        mkdir((native + "/empty").c_str(), 0700);
        sources.push_back(native + "/empty");
      }

      auto job = PrepareArchiveJob(false, sources);
      job.archiveFormat = format.id;
      SetArchiveDestination(job, root, "fixture-" + format.id);
      auto result = Run(job, {});
      if (result.completed != 1 || !result.errors.empty()) {
        check(false, format.id + " fixture: " +
              (result.errors.empty() ? "not completed" : result.errors.front()));
        continue;
      }
      if (format.id == "tar") {
        // Fixture names and nonempty member data contain nonzero bytes. Find
        // the first whole block of the original TAR's trailing zero padding.
        std::ifstream stream(job.destination, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(stream)), {});
        const auto last = bytes.find_last_not_of(char(0));
        const auto end = (last / 512 + 1) * 512;
        check(last != std::string::npos && bytes.size() >= end + 1024,
              "plain TAR fixture includes both end marker blocks");
        const auto path = root + "/malformed.tar";
        for (const auto &tail : {std::string(), std::string(512, 0),
                                 std::string(1024, 0) + bytes}) {
          put(path, bytes.substr(0, end) + tail);
          CompareRequest request{"archive://" + EncodePath(path) + "!/", r};
          request.collectGhosts = true;
          const auto bad = CompareFolders(request);
          check(!bad.complete && !bad.ghosts && !bad.CanCopy(),
                "incomplete or concatenated TAR never publishes a partial inventory");
        }
      }
      auto diff = CompareFolders({native, OpenArchive(job.destination), true});
      check(diff.complete && diff.different == 0 && diff.verified == 1 &&
                state(diff, member, CompareState::Verified),
            format.id + " compares local folder against archive contents by SHA-256" +
                (diff.error.empty() ? "" : ": " + diff.error));
    }
    check(CompareFolders({l, l, true}).complete,
          "same folder comparison is read-only and valid");
    const auto filterLeft = root + "/filter-left";
    const auto filterRight = root + "/filter-right";
    mkdir(filterLeft.c_str(), 0700);
    mkdir(filterRight.c_str(), 0700);
    put(filterLeft + "/a-match", "equal");
    put(filterRight + "/a-match", "equal");
    put(filterRight + "/z-different", "right only");
    check(FilterResetsFocusedRow(filterLeft, filterRight),
          "showing matching entries safely clears the previous row focus and "
          "selection");
    const auto textLeft = root + "/text-left", textRight = root + "/text-right";
    mkdir(textLeft.c_str(), 0700);
    mkdir(textRight.c_str(), 0700);
    check(InspectFromComparison(textLeft, textRight, false),
          "selected local row shows the first text difference without replacing the comparison");
    check(InspectFromComparison(textLeft, textRight, true),
          "selected local row shows the first binary byte difference without replacing the comparison");
    CompareResult limited;
    limited.entries.resize(5);
    limited.entries[0].state = CompareState::SizeMatch;
    limited.entries[1].state = CompareState::DirectoryMatch;
    limited.entries[2].state = CompareState::LinkMatch;
    limited.entries[3].state = CompareState::OnlyRight;
    limited.entries[4].state = CompareState::Unverified;
    auto differences = SelectCompareRows(limited, false, 3);
    auto withMatches = SelectCompareRows(limited, true, 3);
    check(differences.total == 2 &&
              differences.indices == std::vector<size_t>{3, 4} &&
              withMatches.total == 5 &&
              withMatches.indices == std::vector<size_t>{0, 3, 4},
          "the display cap keeps late differences and unverified entries when "
          "showing matches");
  } catch (const std::exception &e) {
    check(false, e.what());
  }
  clean(root);
  std::cout << checks << " checks, " << failures << " failures\n";
  return failures ? 1 : 0;
}
