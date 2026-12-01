// SPDX-License-Identifier: MIT
#include "OperationQueue.h"
#include "JobResultsView.h"
#include <Application.h>
#include <Button.h>
#include <TextView.h>
#include <Window.h>
#include <ctime>
#include <iostream>
#include <string>
#include <vector>

// Force every delivery into the same displayed second.
extern "C" time_t __wrap_time(time_t *result) {
  constexpr time_t now = 1796061600;
  if (result)
    *result = now;
  return now;
}

int main() {
  BApplication app("application/x-vnd.Listi-JobErrorActivityTest");
  auto *window = new BWindow(BRect(0, 0, 700, 300), "Job error activity", B_TITLED_WINDOW, 0);
  OperationQueue queue{BMessenger(window)};
  window->AddChild(queue.View());
  queue.Show();
  auto *history = dynamic_cast<BTextView *>(window->FindView("history"));
  auto *notice = dynamic_cast<BTextView *>(window->FindView("operation error"));
  if (!history || !notice) {
    window->Quit();
    return 2;
  }

  const std::string path = "/boot/home/TEST.TXT";
  const std::string reason = "FAT cannot store the source attribute BEOS:TYPE. "
      "Original retained. Use Copy to explicitly omit Haiku attributes.";
  const std::string first = path + ": " + reason;
  const std::string selected = "Move #1 on TEST.TXT: " + first;
  auto preview = [&](uint32 what) {
    BMessage event(what);
    event.AddInt64("operation", 1);
    event.AddString("path", path.c_str());
    event.AddInt32("state", 3);
    event.AddString("error", selected.c_str());
    queue.PresentEvent(event);
  };
  auto finish = [&](int64 job, const char *summary, const std::vector<std::string> &errors) {
    BMessage event(kJobDone);
    event.AddInt64("operation", job);
    event.AddString("result", summary);
    event.AddString("issue", "Move not confirmed. Check Details before retrying.");
    for (const auto &error : errors)
      event.AddString("error", error.c_str());
    queue.PresentEvent(event);
  };
  const char *one = "Move: 0 completed, 0 skipped, 1 errors";
  const char *three = "Move: 0 completed, 0 skipped, 3 errors";
  const char *guidance = "\"tekst æøå\" is inside \"Arkiv æøå.zip\". Copy the file to a local folder, then open the copy.";
  const std::string timestamp = Listi::TimestampedActivity("");
  auto *button = dynamic_cast<BButton *>(notice->NextSibling());
  if (!button) {
    window->Quit();
    return 3;
  }

  preview(kFileProgress);
  preview(kFileErrorSelected);
  const bool rowVisible = std::string(notice->Text()).find(selected) != std::string::npos;
  finish(1, one, {first});
  BMessage oldDismiss(*button->Message());
  queue.OpenGuidance(guidance, 42);
  preview(kFileErrorSelected);
  preview(kFileErrorSelected);
  const bool guidanceOnTop = std::string(notice->Text()).find(std::string("Info: ") + guidance) !=
                             std::string::npos;
  auto *progress = window->FindView("operations");
  progress->MessageReceived(&oldDismiss);
  const bool staleDismissIgnored = std::string(notice->Text()).find(guidance) != std::string::npos &&
                                   !queue.ErrorDismissed(1, path.c_str());
  BMessage dismissGuidance(*button->Message());

  // The same reason in another job, another file of the same name, and a
  // different reason for the first path must not be removed by text matching.
  const std::string otherFile = "/boot/home/other/TEST.TXT: " + reason;
  const std::string otherCause = path + ": destination became read-only";
  finish(2, three, {first, otherFile, otherCause});
  progress->MessageReceived(&dismissGuidance);
  const bool newestErrorOnTop = std::string(notice->Text()).find("Error: Move not confirmed.") !=
                               std::string::npos;
  queue.DismissOpenGuidance(42);
  const bool paneDismissLeavesErrors = std::string(notice->Text()).find("Error: Move not confirmed.") !=
                                      std::string::npos &&
                                      !queue.ErrorDismissed(1, path.c_str()) &&
                                      !queue.ErrorDismissed(2);
  BMessage standalone(kFileErrorSelected);
  standalone.AddString("error", "Select a file panel first.");
  queue.PresentEvent(standalone);

  const std::string expected = timestamp + "Error: Select a file panel first.\n" +
      timestamp + "#2 " + three + "\n" + first + "\n" + otherFile + "\n" + otherCause + "\n" +
      timestamp + "Info: " + guidance + "\n" +
      timestamp + "#1 " + one + "\n" + first + "\n";
  std::cout << "Recent activity:\n" << history->Text();
  const bool passed = rowVisible && guidanceOnTop && staleDismissIgnored &&
                      newestErrorOnTop && paneDismissLeavesErrors && history->Text() == expected;
  std::cout << (passed ? "PASS" : "FAIL")
            << " same-second arrival order, guarded dismissal, separate files/jobs/causes and one receipt per failure\n";
  window->Quit();
  return passed ? 0 : 1;
}
