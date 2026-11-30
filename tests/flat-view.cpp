// SPDX-License-Identifier: MIT
#include "FileSearch.h"
#include "ScanRowFaults.h"
#include "Common.h"
#include "FileClipboard.h"
#include "FlatView.h"
#include "MainWindowMenu.h"
#include "SearchWorker.h"
#include "SearchWindow.h"
#include "SavedSearches.h"
#include "Shelf.h"
#include "UnavailableVolume.h"
#include <Application.h>
#include <LayoutBuilder.h>
#include <Button.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <Menu.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <String.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>
#include <atomic>
#include <cerrno>
#include <dirent.h>
#include <fstream>
#include <iostream>
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>
#include <string>

using namespace Listi;

namespace {
std::string root, denied;
std::atomic<bool> pauseRoot{false}, dropCompletion{false};
std::atomic<bool> rejectOpen{false};
sem_id openedRoot, resumeRoot;
}

extern "C" status_t __real__ZNK10BMessenger11SendMessageEP8BMessageP8BHandlerl(const BMessenger *, BMessage *, BHandler *, bigtime_t);
extern "C" status_t __wrap__ZNK10BMessenger11SendMessageEP8BMessageP8BHandlerl(const BMessenger *target, BMessage *m, BHandler *reply, bigtime_t timeout) {
  if (m->what == kOpenPaths && rejectOpen.load()) return B_TIMED_OUT;
  if (m->what == kSearchDone && dropCompletion.load()) return B_TIMED_OUT;
  return __real__ZNK10BMessenger11SendMessageEP8BMessageP8BHandlerl(target,m,reply,timeout);
}

extern "C" DIR *__real_opendir(const char *);
extern "C" DIR *__wrap_opendir(const char *path) {
  if (denied == path) {
    errno = EACCES;
    return nullptr;
  }
  if (root == path && pauseRoot.load()) {
    release_sem(openedRoot);
    acquire_sem_etc(resumeRoot, 1, B_RELATIVE_TIMEOUT, 5000000);
  }
  return __real_opendir(path);
}

namespace {
int failures = 0;

void Check(bool success, const char *label) {
  failures += !success;
  std::cout << (success ? "PASS " : "FAIL ") << label << std::endl;
}

template <class Condition> bool Await(Condition condition) {
  const auto deadline = system_time() + 3000000;
  do {
    if (condition())
      return true;
    snooze(10000);
  } while (system_time() < deadline);
  return false;
}

template <class CheckWindow>
bool Inspect(const BMessenger &target, CheckWindow check) {
  if (!target.LockTarget())
    return false;
  BLooper *looper = nullptr;
  auto window = dynamic_cast<BWindow *>(target.Target(&looper));
  const bool passed = window && check(*window);
  looper->Unlock();
  return passed;
}

bool TextContains(BWindow &window, const char *view, const char *text) {
  auto label = dynamic_cast<BStringView *>(window.FindView(view));
  return label && BString(label->Text()).FindFirst(text) >= 0;
}

BColumnListView *Results(BWindow &window) {
  return dynamic_cast<BColumnListView *>(window.FindView("flat results"));
}

std::set<std::string> Folders(const BColumnListView &results) {
  std::set<std::string> folders;
  for (int32 i = 0; i < results.CountRows(); ++i) {
    auto field =
        static_cast<const BStringField *>(results.RowAt(i)->GetField(1));
    folders.insert(field->String());
  }
  return folders;
}

class TestWindow : public BWindow {
public:
  std::string opened;
  int openCount = 0;
  int contextClicks = 0;
  TestWindow() : BWindow(BRect(50, 50, 700, 450), "Test lister", B_TITLED_WINDOW,
                         B_ASYNCHRONOUS_CONTROLS) {}
  void MessageReceived(BMessage *message) override {
    if (message->what == kFlatContext)
      ++contextClicks;
    else if (message->what == kOpenPaths) {
      ++openCount;
      opened = message->GetString("path", "");
    }
    else
      BWindow::MessageReceived(message);
  }
};

BMessenger HostFlatView(const std::shared_ptr<Shelf> &shelf, const char *path) {
  auto *window = new TestWindow();
  BLayoutBuilder::Group<>(window, B_VERTICAL).Add(CreateFlatView(BMessenger(window), shelf, path, 0));
  BMessenger host(window);
  window->Show();
  return host;
}

void SetFilter(BWindow &window, const char *text) {
  auto field = static_cast<BTextControl *>(window.FindView("flat filter"));
  field->SetText(text);
  window.PostMessage(field->ModificationMessage(), field->Target());
}
}

int main() {
  BApplication app("application/x-vnd.Listi-FlatViewTest");
  char pattern[] = "/boot/home/listi-flat-view-XXXXXX";
  if (!mkdtemp(pattern))
    return 2;
  root = pattern;
  denied = root + "/denied";
  const auto nested = root + "/Kitchen BLÅBÆR.ØL";
  const auto first = root + "/same.txt";
  const auto second = nested + "/same.txt";
  mkdir(nested.c_str(), 0700);
  mkdir(denied.c_str(), 0700);
  std::ofstream(first) << "root";
  std::ofstream(second) << "nested";
  struct utimbuf older = {1000000000, 1000000000};
  Check(utime(second.c_str(), &older) == 0, "nested fixture file is older");
  std::ofstream(denied + "/unreadable.txt") << "unreadable";
  symlink(root.c_str(), (nested + "/cycle").c_str());
  symlink(first.c_str(), (root + "/file-link").c_str());

  SearchRequest request;
  request.flat = true;
  request.root = root;
  request.resultLimit = 1;
  auto bounded = SearchFiles(
      request, [] { return true; }, [](const SearchHit &) { return true; });
  Check(bounded.limited && bounded.matched == 1,
        "Flat View explicitly reports a bounded result set");
  request.resultLimit = 5000;
  request.visitLimit = 1;
  bounded = SearchFiles(
      request, [] { return true; }, [](const SearchHit &) { return true; });
  Check(bounded.limited && bounded.visited == 1,
        "Flat View bounds traversal even where no file matches yet");

  auto shelf = std::make_shared<Shelf>();
  auto flat = HostFlatView(shelf, root.c_str());
  Check(
      Await([&] {
        return Inspect(flat, [&](BWindow &window) {
          auto rows = Results(window);
          return rows && rows->CountRows() == 2 &&
                 Folders(*rows) == std::set<std::string>{".", "Kitchen BLÅBÆR.ØL"} &&
                 TextContains(window, "flat status", "Incomplete: 1");
        });
      }),
      "duplicate names retain their origin; links and denied branch are not traversed");
  // Equal names and extensions break ties by the exact path ("Kitchen BLÅBÆR.ØL" < "same.txt").
  // The root file is smaller, but newer, than the nested file.
  Inspect(flat, [&](BWindow &window) {
    auto *rows = Results(window);
    if (!rows || rows->CountRows() != 2)
      return false;
    for (int32 i = 0; i < 2; ++i) {
      auto *row = rows->RowAt(i);
      if (BString(static_cast<BStringField *>(row->GetField(1))->String()) == ".")
        rows->AddToSelection(row);
    }
    return true;
  });
  const bool rootFirstAscending[] = {false, true, false, false, true};
  for (int32 column = 0; column < 5; ++column) {
    for (bool ascending : {true, false}) {
      const bool requested = Inspect(flat, [&](BWindow &window) {
        auto *rows = Results(window);
        if (!rows || rows->CountColumns() != 5)
          return false;
        rows->SetSortColumn(rows->ColumnAt(column), false, ascending);
        return true;
      });
      Check(requested && Await([&] { return Inspect(flat, [&](BWindow &window) {
        auto *rows = Results(window);
        if (rows->CountRows() != 2)
          return false;
        auto *folder = static_cast<BStringField *>(rows->RowAt(0)->GetField(1));
        return (BString(folder->String()) == ".") == (rootFirstAscending[column] == ascending) &&
               FlatSelectedFile(*window.FindView("flat view")) == first;
      }); }), "Flat View heading sorts in requested direction with deterministic ties");
    }
  }
  Inspect(flat, [&](BWindow &window) {
    if (auto rows = Results(window)) {
      for (int32 i = 0; i < rows->CountRows(); ++i) {
        auto row = rows->RowAt(i);
        auto folder = static_cast<BStringField *>(row->GetField(1));
        if (BString(folder->String()) == ".")
          rows->AddToSelection(row);
      }
      rows->SelectionChanged();
      Check(FlatSelectedFile(*window.FindView("flat view")) == first,
            "Inspector selection uses the exact original path");
    }
    SetFilter(window, "blåbær.øl");
    return true;
  });
  Check(Await([&] {
          return Inspect(flat, [&](BWindow &window) {
            auto rows = Results(window);
            return rows && rows->CountRows() == 1 &&
                   !rows->CurrentSelection() &&
                   FlatSelectedFile(*window.FindView("flat view")).empty() &&
                   Folders(*rows) == std::set<std::string>{"Kitchen BLÅBÆR.ØL"};
          });
        }),
        "folder filtering preserves shown origins and deselects hidden files");
  Inspect(flat, [&](BWindow &window) {
    SetFilter(window, "sAmE");
    return true;
  });
  Check(Await([&] {
          return Inspect(flat, [&](BWindow &window) {
            auto rows = Results(window);
            if (!rows || rows->CountRows() != 2)
              return false;
            rows->AddToSelection(rows->RowAt(0));
            rows->AddToSelection(rows->RowAt(1));
            rows->SelectionChanged();
            Check(FlatSelectedFile(*window.FindView("flat view")).empty(),
                  "Inspector clears for multiple selected files");
            auto button =
                static_cast<BButton *>(window.FindView("add flat selection"));
            button->Invoke();
            return true;
          });
        }),
        "case-insensitive name filter shows both originals for selection");
  Check(Await([&] {
          const auto snapshot = shelf->Snapshot();
          std::set<std::string> paths;
          for (const auto &entry : snapshot.entries)
            paths.insert(entry.path);
          return paths == std::set<std::string>{first, second};
        }),
        "multi-selection adds the exact originals to the shared Shelf");

  Check(Inspect(flat, [&](BWindow &window) {
    auto *view = window.FindView("flat view");
    auto *rows = Results(window);
    BMessage none(kNone), all(kAll), invert(kInvert), copy(kClipboardCopy);
    view->MessageReceived(&none);
    if (rows->CurrentSelection())
      return false;
    view->MessageReceived(&all);
    auto selected = FlatSelection(*view);
    if (std::set<std::string>(selected.sources.begin(), selected.sources.end()) !=
        std::set<std::string>{first, second})
      return false;
    view->MessageReceived(&invert);
    if (rows->CurrentSelection())
      return false;
    for (int32 i = 0; i < rows->CountRows(); ++i) {
      auto *row = rows->RowAt(i);
      if (BString(static_cast<BStringField *>(row->GetField(1))->String()) == "Kitchen BLÅBÆR.ØL")
        rows->SetFocusRow(row, true);
    }
    if (!be_clipboard->Lock())
      return false;
    const BMessage previous(*be_clipboard->Data());
    be_clipboard->Unlock();
    view->MessageReceived(&copy);
    if (!be_clipboard->Lock())
      return false;
    const auto copied = ReadFileClipboard(*be_clipboard->Data());
    *be_clipboard->Data() = previous;
    be_clipboard->Commit();
    be_clipboard->Unlock();
    rejectOpen = true;
    rows->ItemInvoked();
    return copied.size() == 1 && copied.front().path == second;
  }), "selection commands, native file clipboard and invocation use the selected nested file");
  Check(Await([&] { return Inspect(flat, [](BWindow &window) {
    return TextContains(window, "flat Shelf status", "Open request was not sent") &&
           static_cast<TestWindow &>(window).openCount == 0;
  }); }), "rejected double-click reports non-delivery and does not open the file");
  rejectOpen = false;
  Inspect(flat, [](BWindow &window) {
    BMessage retry(kOpenSystem);
    window.FindView("flat view")->MessageReceived(&retry);
    return true;
  });
  Check(Await([&] { return Inspect(flat, [&](BWindow &window) {
    auto &host = static_cast<TestWindow &>(window);
    return host.opened == second && host.openCount == 1 &&
           TextContains(window, "flat Shelf status", "Open request sent");
  }); }), "explicit retry dispatches the nested file exactly once");

  auto rightClickRootFile = [&](bool selectAll) {
    return Inspect(flat, [&](BWindow &window) {
      auto *rows = Results(window);
      if (selectAll) {
        BMessage all(kAll);
        window.FindView("flat view")->MessageReceived(&all);
      }
      for (int32 i = 0; i < rows->CountRows(); ++i) {
        auto *row = rows->RowAt(i);
        BRect rect;
        if (BString(static_cast<BStringField *>(row->GetField(1))->String()) == "." &&
            rows->GetRowRect(row, &rect)) {
          BMessage click(B_MOUSE_DOWN);
          click.AddInt32("buttons", B_SECONDARY_MOUSE_BUTTON);
          click.AddPoint("where", BPoint(10, (rect.top + rect.bottom) / 2));
          return window.PostMessage(&click, rows->ScrollView()) == B_OK;
        }
      }
      return false;
    });
  };
  auto contextSelection = [&](int clicks, const std::set<std::string> &expected) {
    return Await([&] { return Inspect(flat, [&](BWindow &window) {
      const auto selected = FlatSelection(*window.FindView("flat view"));
      return static_cast<TestWindow &>(window).contextClicks == clicks &&
             std::set<std::string>(selected.sources.begin(), selected.sources.end()) == expected;
    }); });
  };
  Check(rightClickRootFile(false) && contextSelection(1, {first}),
        "right-clicking an unselected row targets that file only");
  Check(rightClickRootFile(true) && contextSelection(2, {first, second}),
        "right-clicking within a multi-selection preserves both file references");

  shelf->Clear();
  rename(second.c_str(), (second + ".old").c_str());
  std::ofstream(second) << "replacement";
  Inspect(flat, [&](BWindow &window) {
    auto button = static_cast<BButton *>(window.FindView("add flat selection"));
    button->Invoke();
    return true;
  });
  Check(
      Await([&] {
        return Inspect(flat, [&](BWindow &window) {
          return TextContains(window, "flat Shelf status", "changed");
        });
      }) &&
          shelf->Snapshot().entries.empty(),
      "a replacement rejects the entire frozen selection instead of collecting its new identity");

  flat.SendMessage(B_QUIT_REQUESTED);
  Check(Await([&] { return !flat.IsValid(); }), "Flat View closes cleanly");

  openedRoot = create_sem(0, "flat test worker started");
  resumeRoot = create_sem(0, "flat test worker may finish");
  pauseRoot = true;
  auto scanning = HostFlatView(shelf, root.c_str());
  Check(acquire_sem_etc(openedRoot, 1, B_RELATIVE_TIMEOUT, 3000000) == B_OK,
        "scan is running on a worker while the window is open");
  Inspect(scanning, [](BWindow &window) {
    auto *stop = dynamic_cast<BButton *>(window.FindView("cancel flat scan"));
    return stop && stop->Invoke() == B_OK;
  });
  Check(
      Await([&] {
        return Inspect(scanning, [&](BWindow &window) {
          return TextContains(window, "flat status",
                              "Incomplete: scan stopped.");
        });
      }),
      "Stop marks a partial snapshot incomplete without waiting for the scanner");
  pauseRoot = false;
  scanning.SendMessage(B_QUIT_REQUESTED);
  Check(Await([&] { return !scanning.IsValid(); }),
        "cancelled Flat View closes before blocked opendir is released");
  release_sem(resumeRoot);
  dropCompletion = true;
  auto lost = HostFlatView(shelf, root.c_str());
  Check(Await([&] { return Inspect(lost, [](BWindow &window) {
      return TextContains(window, "flat status", "Incomplete: results could not be delivered.");
    }); }), "failed terminal delivery cannot leave Flat View scanning indefinitely");
  auto search = OpenFileSearch(BMessenger(), 0, nested.c_str(), SavedSearches{}.Message());
  Check(Inspect(search, [](BWindow &window) {
    auto field = dynamic_cast<BTextControl *>(window.FindView("search expression"));
    if (!field)
      return false;
    field->SetText("same");
    return window.PostMessage(kSearchStart) == B_OK;
  }), "start Find files with a real name criterion");
  Check(Await([&] { return Inspect(search, [](BWindow &window) {
    return TextContains(window, "search status", "could not be delivered");
  }); }), "Find files exposes a lost completion and allows retry");
  dropCompletion = false;
  search.SendMessage(kSearchStart);
  Check(Await([&] { return Inspect(search, [](BWindow &window) {
    return TextContains(window, "search status", "Complete snapshot");
  }); }), "a new search completes after the failed generation");
  // Use the visible sort menu. Both filenames are real matching entries;
  // changing order must not change which original the user selected.
  auto searchRows = [](BWindow &window) {
    return dynamic_cast<BColumnListView *>(window.FindView("search results"));
  };
  auto sortBy = [&](int32 order) {
    return Inspect(search, [&](BWindow &window) {
      auto field = dynamic_cast<BMenuField *>(window.FindView("result order"));
      auto item = field ? field->Menu()->ItemAt(order) : nullptr;
      return item && static_cast<BInvoker *>(item)->Invoke() == B_OK;
    });
  };
  auto resultName = [](BRow *row) {
    return std::string(static_cast<BStringField *>(row->GetField(0))->String());
  };
  Check(sortBy(1) && Await([&] {
    return Inspect(search, [&](BWindow &window) {
      auto rows = searchRows(window);
      if (!rows || rows->CountRows() != 2 ||
          resultName(rows->RowAt(0)) != "same.txt" ||
          resultName(rows->RowAt(1)) != "same.txt.old")
        return false;
      rows->AddToSelection(rows->RowAt(0));
      return true;
    });
  }), "standalone search sorts ascending by filename");
  Check(sortBy(2) && Await([&] {
    return Inspect(search, [&](BWindow &window) {
      auto rows = searchRows(window);
      return rows && rows->CountRows() == 2 &&
             resultName(rows->RowAt(0)) == "same.txt.old" &&
             resultName(rows->RowAt(1)) == "same.txt" &&
             rows->CurrentSelection() == rows->RowAt(1);
    });
  }), "descending sort keeps the selected original");
  // Same-criteria refresh reconciles with the last complete snapshot. A new
  // hit distinguishes the finished refresh from the still-visible old rows.
  const auto newest = nested + "/same.zzz";
  std::ofstream(newest) << "new hit";
  search.SendMessage(kSearchStart);
  Check(Await([&] {
    return Inspect(search, [&](BWindow &window) {
      auto rows = searchRows(window);
      return rows && rows->CountRows() == 3 &&
             resultName(rows->RowAt(0)) == "same.zzz" &&
             resultName(rows->RowAt(1)) == "same.txt.old" &&
             resultName(rows->RowAt(2)) == "same.txt" &&
             rows->CurrentSelection() == rows->RowAt(2) &&
             TextContains(window, "search status", "Complete snapshot");
    });
  }), "refresh inserts the new hit in sort order and keeps the selected original");
  unlink(newest.c_str());
  search.SendMessage(B_QUIT_REQUESTED);
  Check(Await([&] { return !search.IsValid(); }), "Find files closes after retry");
  bool closedEveryTime = true;
  for (int i = 0; i < 24 && closedEveryTime; ++i) {
    auto transient = OpenFileSearch(BMessenger(), 0, nested.c_str(),
                                    SavedSearches{}.Message());
    transient.SendMessage(B_QUIT_REQUESTED);
    closedEveryTime = Await([&] { return !transient.IsValid(); });
  }
  Check(closedEveryTime, "standalone searches can close immediately on open");
  lost.SendMessage(B_QUIT_REQUESTED);
  Check(Await([&] { return !lost.IsValid(); }), "close after lost completion");
  delete_sem(openedRoot);
  delete_sem(resumeRoot);

  const auto blocked = nested + "/unavailable";
  const auto blockedFile = blocked + "/third.txt";
  mkdir(blocked.c_str(), 0700);
  std::ofstream(blockedFile) << "unavailable";
  auto refreshed = HostFlatView(shelf, nested.c_str());
  auto scanShows = [&](int32 count, const char *status) {
    return Await([&] {
      return Inspect(refreshed, [&](BWindow &window) {
        auto *rows = Results(window);
        return rows && rows->CountRows() == count &&
               TextContains(window, "flat status", status);
      });
    });
  };
  Check(scanShows(3, "Scan complete"), "Flat View initially scans the whole folder");

  auto copyInOrder = [&](bool ascending, const std::string &earlier,
                         const std::string &later) {
    const bool requested = Inspect(refreshed, [&](BWindow &window) {
      auto *rows = Results(window);
      rows->SetSortColumn(rows->ColumnAt(0), false, ascending);
      return true;
    });
    const auto &firstPath = ascending ? earlier : later;
    const auto &lastPath = ascending ? later : earlier;
    return requested && Await([&] {
      return Inspect(refreshed, [&](BWindow &window) {
        auto *rows = Results(window);
        return rows && rows->CountRows() >= 2 &&
               resultName(rows->RowAt(0)) == firstPath.substr(firstPath.rfind('/') + 1) &&
               resultName(rows->RowAt(rows->CountRows() - 1)) ==
                   lastPath.substr(lastPath.rfind('/') + 1);
      });
    }) && Inspect(refreshed, [&](BWindow &window) {
      if (!be_clipboard->Lock())
        return false;
      const BMessage previous(*be_clipboard->Data());
      be_clipboard->Unlock();
      BMessage copy(kCopyPaths);
      window.FindView("flat view")->MessageReceived(&copy);
      if (!be_clipboard->Lock())
        return false;
      const void *data = nullptr;
      ssize_t size = 0;
      const bool matches =
          be_clipboard->Data()->FindData("text/plain", B_MIME_TYPE, &data, &size) == B_OK &&
          std::string(static_cast<const char *>(data), size) == firstPath + "\n" + lastPath;
      *be_clipboard->Data() = previous;
      const status_t restored = be_clipboard->Commit();
      be_clipboard->Unlock();
      return matches && restored == B_OK &&
             TextContains(window, "flat Shelf status", "Selection copied as text.");
    });
  };
  const auto oldSecond = second + ".old";
  const bool selectedSubset = Inspect(refreshed, [&](BWindow &window) {
    auto *rows = Results(window);
    if (!rows || rows->CountRows() != 3)
      return false;
    // Select the earlier filename first, then leave selections intact across
    // the sort reversal so selection order cannot match both display orders.
    for (const char *name : {"same.txt", "third.txt"}) {
      for (int32 i = 0; i < rows->CountRows(); ++i) {
        auto *row = rows->RowAt(i);
        if (resultName(row) == name)
          rows->AddToSelection(row);
      }
    }
    rows->SelectionChanged();
    return true;
  });
  Check(selectedSubset && copyInOrder(true, second, blockedFile),
        "Copy paths follows ascending Flat View order for a noncontiguous subset");
  Check(selectedSubset && copyInOrder(false, second, blockedFile),
        "Copy paths follows descending Flat View order without reselecting");

  Inspect(refreshed, [](BWindow &window) {
    SetFilter(window, "same");
    return true;
  });
  const bool selectedFiltered = scanShows(2, "Scan complete") &&
      Inspect(refreshed, [](BWindow &window) {
        BMessage all(kAll);
        window.FindView("flat view")->MessageReceived(&all);
        return true;
      });
  Check(selectedFiltered && copyInOrder(true, second, oldSecond),
        "Copy paths follows ascending Flat View order after filtering");
  Check(selectedFiltered && copyInOrder(false, second, oldSecond),
        "Copy paths follows descending Flat View order after filtering");
  Inspect(refreshed, [](BWindow &window) {
    SetFilter(window, "");
    return true;
  });
  Check(scanShows(3, "Scan complete"), "clearing the filter restores all rows");

  auto refresh = [&] {
    return Inspect(refreshed, [](BWindow &window) {
      return window.PostMessage(kRefresh, window.FindView("flat view")) == B_OK;
    });
  };
  for (auto fault : {ScanFault::Append, ScanFault::Decode}) {
    ScanFault::Arm(fault, kSearchRows);
    Check(refresh() && scanShows(1, "Incomplete:") && ScanFault::calls >= 2,
          "failed middle hit cannot certify a partial Flat View");
    ScanFault::Arm(ScanFault::None, 0);
    Check(refresh() && scanShows(3, "Scan complete"),
          "refresh after a broken hit recovers all files");
  }
  InterruptedVolumes().Block(blocked);
  const bool refreshPosted = refresh();
  Check(refreshPosted && scanShows(2, "Incomplete: 1"),
        "Flat View refresh keeps healthy files and reports the unavailable branch");
  refreshed.SendMessage(B_QUIT_REQUESTED);
  Check(Await([&] { return !refreshed.IsValid(); }), "close after incomplete refresh");
  unlink(blockedFile.c_str());
  rmdir(blocked.c_str());

  for (const auto &path : {first, second, second + ".old", nested + "/cycle",
                           root + "/file-link", denied + "/unreadable.txt"})
    unlink(path.c_str());
  rmdir(nested.c_str());
  rmdir(denied.c_str());
  rmdir(root.c_str());
  return failures ? 1 : 0;
}
