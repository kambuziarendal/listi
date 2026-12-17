// SPDX-License-Identifier: MIT
#include "Common.h"
#include "FolderTabs.h"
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
#include <Region.h>
#include <Screen.h>
#include <StringView.h>
#include <Window.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unistd.h>

namespace fs = std::filesystem;
namespace {
std::atomic<bool> holdA{true}, holdB{true}, active{false};

// Exercise a real, partially copied file without racing the local disk. Only
// fixture writes are gated; no progress or throughput messages are injected.
std::atomic<size_t> pacedBytes{0};
std::atomic<bool> reachedA{false}, reachedB{false};
constexpr char kPaced[] = "rate-A-1", kHoldA[] = "rate-A-2", kHoldB[] = "rate-B-1";
std::string Payload(const char *marker) {
  std::string result;
  while (result.size() < 1024 * 1024) result += marker;
  return result;
}
void Check(bool ok, const std::string &reason) {
  if (!ok) throw std::runtime_error(reason);
}
template<class F> void Wait(BWindow &w, const std::string &reason, F ready, const std::string *detail = nullptr) {
  for (int i = 0; i < 500; ++i) {
    { BAutolock lock(&w); if (lock.IsLocked() && ready()) return; }
    snooze(20000);
  }
  std::ostringstream out;
  out << reason << "; paced bytes written=" << pacedBytes.load()
      << ", reached gates A/B=" << reachedA.load() << "/" << reachedB.load();
  if (detail) out << "; " << *detail;
  throw std::runtime_error(out.str());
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
std::string Frame(BRect r) {
  std::ostringstream out;
  out << "(" << r.left << "," << r.top << ")-(" << r.right << "," << r.bottom << ")";
  return out.str();
}
bool HasVisibleBar(BWindow &w, BView &graph, std::ostringstream &observation) {
  const BRect local = graph.Bounds().InsetByCopy(1, 2);
  BRect area = graph.ConvertToScreen(local);
  BScreen screen(&w);
  const auto window = w.Frame();
  observation << " graph interior=" << Frame(area) << " window=" << Frame(window)
              << " screen=" << Frame(screen.Frame());
  if (area.Width() < 16 || area.Height() < 6 || !screen.Frame().Contains(area) ||
      !window.Contains(area)) {
    observation << " outside capture bounds";
    return false;
  }
  for (auto *parent = graph.Parent(); parent; parent = parent->Parent()) {
    if (!parent->ConvertToScreen(parent->Bounds()).Contains(area)) {
      observation << " clipped by " << (parent->Name() ? parent->Name() : "unnamed view");
      return false;
    }
  }
  BBitmap capture(BRect(0, 0, area.IntegerWidth(), area.IntegerHeight()), B_RGB32);
  w.Sync();
  auto foreground = [&] {
    if (graph.Window() == &w && w.IsActive() && w.IsFront()) return true;
    observation << " graph requires the active foreground window";
    return false;
  };
  // A floating window can cover the graph even when its window is frontmost.
  BRegion before, after;
  status_t status = capture.InitCheck();
  if (status == B_OK) {
    if (!foreground()) return false;
    graph.GetClippingRegion(&before);
    status = screen.ReadBitmap(&capture, false, &area);
    graph.GetClippingRegion(&after);
    if (!foreground()) return false;
  }
  if (status != B_OK) {
    observation << " bitmap status=" << status;
    return false;
  }
  int visible = 0;
  const auto bar = ui_color(B_STATUS_BAR_COLOR);
  for (int y = 0; y <= capture.Bounds().IntegerHeight(); ++y) {
    const auto *pixel = static_cast<const uint8 *>(capture.Bits()) + y * capture.BytesPerRow();
    for (int x = 0; x <= capture.Bounds().IntegerWidth(); ++x, pixel += 4) {
      const int32 gx = int32(local.left) + x, gy = int32(local.top) + y;
      if (!before.Contains(gx, gy) || !after.Contains(gx, gy)) continue;
      ++visible;
      if (pixel[2] == bar.red && pixel[1] == bar.green && pixel[0] == bar.blue)
        return true;
    }
  }
  if (!visible) {
    observation << " graph covered or visibility changed during capture";
    return false;
  }
  observation << " no status-bar pixels among " << visible << " visible pixels (RGB "
              << int(bar.red) << ","
              << int(bar.green) << "," << int(bar.blue) << ")";
  return false;
}
std::string Reading(BWindow &w, const fs::path &dir, bool measured, bool completed = false) {
  std::string value, detail;
  Wait(w, "Visible rate for " + dir.string(), [&] {
    auto *label = dynamic_cast<BStringView *>(w.FindView("copy rate destination"));
    auto *link = dynamic_cast<BButton *>(w.FindView("open receipt copy destination"));
    const bool linked = link && !link->IsHidden();
    const bool staticLabel = label && !label->IsHidden();
    const char *shown = linked ? link->Label() : staticLabel ? label->Text() : "";
    auto *text = dynamic_cast<BStringView *>(w.FindView("copy rate reading"));
    auto *graph = w.FindView("copy rate graph");
    auto *picker = dynamic_cast<BMenuField *>(w.FindView("job-picker"));
    auto *job = picker ? picker->Menu()->FindMarked() : nullptr;
    std::ostringstream observation;
    value = text ? text->Text() : "<missing>";
    observation << "selected=" << (job ? job->Label() : "<none>")
                << " destination=" << shown
                << " reading=" << value << " windowFront=" << w.IsFront()
                << " visible(label/text/graph)=" << (linked || staticLabel) << "/"
                << (text && !text->IsHidden()) << "/" << (graph && !graph->IsHidden());
    bool ok = linked == completed && staticLabel == !completed && strstr(shown, dir.c_str()) &&
              text && !text->IsHidden() && graph && w.IsFront();
    if (ok && measured) {
      double rate = 0;
      ok = std::sscanf(value.c_str(), "Last %lf", &rate) == 1 && rate > 0 &&
           value.find("MiB/s") != std::string::npos && !graph->IsHidden() &&
           HasVisibleBar(w, *graph, observation);
    } else if (ok) {
      ok = value == "No transfer measured" && graph->IsHidden();
    }
    detail = observation.str();
    return ok;
  }, &detail);
  std::cout << "PASS selected " << dir.filename() << ": " << detail << std::endl;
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
    // Exercise the integrated graph on the actual display, not at the
    // browser's cascaded position (which can leave part of it off screen).
    const BRect screen = BScreen(w).Frame();
    w->MoveTo(screen.left + 8, screen.top + 32);
    w->ResizeTo(screen.Width() - 16, screen.Height() - 48);
    w->MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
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
  Wait(*w, "First MiB written and second half held", [&] {
    return pacedBytes == 1024 * 1024 && reachedA;
  });
  Reading(*w, a, true);
  holdA = false;
  PickJob(*w, "one.bin", "Done");
  const auto savedA = Reading(*w, a, true, true);

  copy("two.bin", b);
  PickJob(*w, "two.bin", "Running");
  Wait(*w, "B held before its first write", [&] { return reachedB.load(); });
  Reading(*w, b, false); // No B writes yet: must not display A's measurement.
  holdB = false;
  PickJob(*w, "two.bin", "Done");
  Reading(*w, b, true, true);
  PickJob(*w, "one.bin", "Done");
  Check(Reading(*w, a, true, true) == savedA, "B changed the measured history for A");

  auto &bar = dynamic_cast<Listi::PanelTools *>(w->FindView("first panel tools"))->FolderBar();
  int64 previous;
  size_t count;
  {
    BAutolock lock(w);
    previous = bar.ActiveId();
    count = bar.Count();
    auto *link = dynamic_cast<BButton *>(w->FindView("open receipt copy destination"));
    Check(link && !link->IsHidden() && (link->Flags() & B_NAVIGABLE) &&
          link->Invoke() == B_OK, "Activate the completed A destination, not the latest B job");
  }
  Wait(*w, "Click selected receipt opens its destination and leaves other panel alone", [&] {
    return !left.IsScanning() && left.Path() == a && right.Path() == b &&
           bar.Count() == count + 1 && bar.ActiveId() != previous;
  });
  { BAutolock lock(w); Menu(*w, Listi::kTabClose); }
  Wait(*w, "Original browser tab and source folder preserved", [&] {
    return !left.IsScanning() && left.Path() == src && bar.ActiveId() == previous && bar.Count() == count;
  });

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
    if (!memcmp(data, kPaced, 8)) {
      snooze(150000);
      const ssize_t written = __real_write(fd, data, size);
      if (written > 0) pacedBytes += written;
      return written;
    }
    if (!memcmp(data, kHoldA, 8) || !memcmp(data, kHoldB, 8)) {
      const bool first = !memcmp(data, kHoldA, 8);
      (first ? reachedA : reachedB) = true;
      const auto &held = first ? holdA : holdB;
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
