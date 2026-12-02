// SPDX-License-Identifier: MIT
#include "Common.h"
#include "MainWindow.h"
#include "Pane.h"
#include "PanelTools.h"
#include <Application.h>
#include <Autolock.h>
#include <Bitmap.h>
#include <Button.h>
#include <MenuBar.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Screen.h>
#include <StringView.h>
#include <Window.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <unistd.h>

namespace fs = std::filesystem;
namespace {
std::atomic<bool> holdA{true}, holdB{true}, active{false};

// Exercise a real, partially copied file without racing the local disk. Only
// fixture writes are gated; no progress or throughput messages are injected.
constexpr char kPaced[] = "rate-A-1", kHoldA[] = "rate-A-2", kHoldB[] = "rate-B-1";
std::string Payload(const char *marker) {
  std::string result;
  while (result.size() < 1024 * 1024) result += marker;
  return result;
}
void Check(bool ok, const std::string &reason) {
  if (!ok) throw std::runtime_error(reason);
}
template<class F> void Wait(BWindow &w, const std::string &reason, F ready) {
  for (int i = 0; i < 500; ++i) {
    { BAutolock lock(&w); if (ready()) return; }
    snooze(20000);
  }
  throw std::runtime_error(reason);
}
std::string Read(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  Check(in.good(), "Cannot read " + p.string());
  return {std::istreambuf_iterator<char>(in), {}};
}
void Menu(BWindow &w, uint32 what) {
  w.MenusBeginning();
  auto *item = static_cast<BMenuBar *>(w.FindView("menu"))->FindItem(what);
  Check(item && item->IsEnabled() && static_cast<BInvoker *>(item)->Invoke() == B_OK,
        "Required file or Operations menu item unavailable");
}
void PickJob(BWindow &w, const char *name, const char *state) {
  Wait(w, std::string("Job picker: ") + name + " " + state, [&] {
    auto *picker = dynamic_cast<BMenuField *>(w.FindView("job-picker"));
    if (!picker || picker->IsHidden()) return false;
    for (int i = 0; auto *item = picker->Menu()->ItemAt(i); ++i)
      if (strstr(item->Label(), name) && strstr(item->Label(), state))
        return static_cast<BInvoker *>(item)->Invoke() == B_OK;
    return false;
  });
}
bool HasVisibleBar(BView &graph) {
  const BRect area = graph.ConvertToScreen(graph.Bounds()).InsetByCopy(1, 2);
  BScreen screen(graph.Window());
  if (area.Width() < 16 || area.Height() < 6 || !screen.Frame().Contains(area) ||
      !graph.Window()->ConvertToScreen(graph.Window()->Bounds()).Contains(area))
    return false;
  BBitmap capture(BRect(0, 0, area.IntegerWidth(), area.IntegerHeight()), B_RGB32);
  if (capture.InitCheck() != B_OK || screen.ReadBitmap(&capture, false, &area) != B_OK)
    return false;
  const auto bar = ui_color(B_STATUS_BAR_COLOR);
  for (int y = 0; y <= capture.Bounds().IntegerHeight(); ++y) {
    const auto *pixel = static_cast<const uint8 *>(capture.Bits()) + y * capture.BytesPerRow();
    for (int x = 0; x <= capture.Bounds().IntegerWidth(); ++x, pixel += 4)
      if (pixel[2] == bar.red && pixel[1] == bar.green && pixel[0] == bar.blue)
        return true;
  }
  return false;
}
std::string Reading(BWindow &w, const fs::path &dir, bool measured) {
  std::string value;
  Wait(w, "Visible rate for " + dir.string(), [&] {
    auto *label = dynamic_cast<BStringView *>(w.FindView("copy rate destination"));
    auto *text = dynamic_cast<BStringView *>(w.FindView("copy rate reading"));
    auto *graph = w.FindView("copy rate graph");
    if (!label || label->IsHidden() || !strstr(label->Text(), dir.c_str()) ||
        !text || text->IsHidden() || !graph) return false;
    value = text->Text();
    if (!measured) return value == "No transfer measured" && graph->IsHidden();
    double rate = 0;
    return std::sscanf(value.c_str(), "Last %lf", &rate) == 1 && rate > 0 &&
        value.find("MiB/s") != std::string::npos && !graph->IsHidden() && HasVisibleBar(*graph);
  });
  std::cout << "PASS selected " << dir.filename() << ": " << value << std::endl;
  return value;
}

void Run(const fs::path &root) {
  const auto src = root/"src", a = root/"drive-A", b = root/"drive-B";
  for (const auto &path : {src, a, b}) fs::create_directory(path);
  const auto aData = Payload(kPaced) + Payload(kHoldA), bData = Payload(kHoldB);
  std::ofstream(src/"one.bin", std::ios::binary) << aData;
  std::ofstream(src/"two.bin", std::ios::binary) << bData;
  std::ofstream(a/"existing") << "keep A";
  std::ofstream(b/"existing") << "keep B";
  const auto aTime = fs::last_write_time(src/"one.bin"), bTime = fs::last_write_time(src/"two.bin");

  Preferences prefs;
  prefs.workspace = Workspace::tviskipt;
  prefs.operationsInWindow = false;
  auto *w = CreateMainWindow(prefs, {}, {}, false, {}, false);
  auto &left = dynamic_cast<Listi::PanelTools *>(w->FindView("first panel tools"))->Files();
  auto &right = dynamic_cast<Listi::PanelTools *>(w->FindView("second panel tools"))->Files();
  w->Show();
  {
    BAutolock lock(w);
    w->Activate();
    left.Navigate(src.c_str());
    Menu(*w, kShowJobs);
  }
  Wait(*w, "Operations > Show details", [&] {
    auto *button = dynamic_cast<BButton *>(w->FindView("operation details"));
    return button && !button->IsHidden() && button->Invoke() == B_OK;
  });
  auto copy = [&](const char *name, const fs::path &where) {
    { BAutolock lock(w); right.Navigate(where.c_str()); }
    Wait(*w, "Files > Copy to other panel", [&] {
      if (left.IsScanning() || right.IsScanning() || left.Path() != src || right.Path() != where)
        return false;
      left.FocusList();
      Check(left.MatchPattern(name, true) == 1, "Select a single real source");
      Menu(*w, kCopy);
      return true;
    });
  };

  active = true;
  copy("one.bin", a);
  PickJob(*w, "one.bin", "Running");
  Reading(*w, a, true);
  holdA = false;
  PickJob(*w, "one.bin", "Done");
  const auto savedA = Reading(*w, a, true);

  copy("two.bin", b);
  PickJob(*w, "two.bin", "Running");
  Reading(*w, b, false); // No B writes yet: must not display A's measurement.
  holdB = false;
  PickJob(*w, "two.bin", "Done");
  Reading(*w, b, true);
  PickJob(*w, "one.bin", "Done");
  Check(Reading(*w, a, true) == savedA, "B changed the measured history for A");

  active = false;
  Check(Read(src/"one.bin") == aData && Read(a/"one.bin") == aData &&
        Read(src/"two.bin") == bData && Read(b/"two.bin") == bData &&
        fs::last_write_time(src/"one.bin") == aTime && fs::last_write_time(src/"two.bin") == bTime &&
        Read(a/"existing") == "keep A" && Read(b/"existing") == "keep B" &&
        !fs::exists(b/"one.bin") && !fs::exists(a/"two.bin"), "Source or destination mismatch");
  std::cout << "PASS source bytes and mtimes, both delivered payloads and unrelated destination files\n";
  w->Lock();
  w->Quit();
}
}

extern "C" ssize_t __real_write(int fd, const void *data, size_t size);
extern "C" ssize_t __wrap_write(int fd, const void *data, size_t size) {
  if (active && size >= 8) {
    if (!memcmp(data, kPaced, 8)) snooze(150000);
    if (!memcmp(data, kHoldA, 8) || !memcmp(data, kHoldB, 8)) {
      const auto &held = !memcmp(data, kHoldA, 8) ? holdA : holdB;
      while (active && held) snooze(20000);
    }
  }
  return __real_write(fd, data, size);
}

int main() {
  BApplication app("application/x-vnd.Listi-CopyDestinationRateTest");
  char path[] = "/tmp/listi-rate-XXXXXX";
  if (!mkdtemp(path)) return 1;
  try {
    Run(fs::canonical(path));
    fs::remove_all(path);
  } catch (const std::exception &e) {
    active = false;
    std::cerr << "FAIL " << e.what() << std::endl;
    return 1;
  }
}
