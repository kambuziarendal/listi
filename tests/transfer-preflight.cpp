// SPDX-License-Identifier: MIT
#include "OperationQueue.h"
#include "Fat32CopyCheck.h"
#include "CopyTiming.h"
#include "DeferredCopy.h"
#include "DisplayPathBytes.h"
#include "TransferCommand.h"
#include <Application.h>
#include <LayoutBuilder.h>
#include <Window.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <dirent.h>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <set>
#include <sys/utsname.h>

using namespace Listi;
namespace fs = std::filesystem;
namespace {
const uint32 kPrepare = 'prep', kCancelFromWindow = 'cncl';
constexpr bigtime_t timeout = 15000000;
std::atomic<thread_id> uiThread{-1};
sem_id scanPaused, resumeScan;
std::atomic<bool> pauseScan{false};
std::atomic<int> reads{0}, uiOpens{0};
thread_local DIR *watched;
thread_local bool injectSizes = false;
thread_local const char *testRevision = nullptr;

struct Fixture {
  fs::path root;
  Fixture() {
    char name[] = "/tmp/Listi-preflight-XXXXXX";
    if (!mkdtemp(name))
      throw std::runtime_error("Cannot create fixture");
    root = fs::canonical(name);
  }
  ~Fixture() { std::error_code ec; fs::remove_all(root, ec); }
};
void Require(bool ok, const char *label) {
  if (!ok)
    throw std::runtime_error(label);
}
void BackupDiskIdentifiers() {
  uint8_t page[] = {0, 0x83, 0, 12, 1, 3, 0, 8, 0x50, 1, 2, 3, 4, 5, 6, 7};
  const std::string id(reinterpret_cast<char *>(page + 8), 8);
  Require(ScsiBackupIdentifier(page, sizeof(page)) == id, "lost logical unit WWN");
  Require(ScsiBackupIdentifier(page, sizeof(page) - 1).empty(), "accepted truncated VPD");
  page[5] = 0x13;
  Require(ScsiBackupIdentifier(page, sizeof(page)).empty(), "accepted a port as disk identity");
  page[5] = 3;
  page[4] = 2;
  Require(ScsiBackupIdentifier(page, sizeof(page)).empty(), "accepted a textual serial as a WWN");
  puts("PASS backup identifier: binary logical-unit NAA only, not port, text or truncated page");
}
void Fat32Boundaries(const fs::path &base) {
  const auto root = base / "selected", folder = root / "nested", out = base / "out";
  fs::create_directories(folder);
  fs::create_directories(out);
  std::ofstream(root / "first") << "small";
  std::ofstream(root / "too-large") << "over";
  std::ofstream(folder / "boundary") << "at limit plus one";
  std::ofstream(folder / "fits") << "at limit";
  fs::create_directory_symlink(root, folder / "loop");
  Job job{Action::Copy, {(root / "first").string(), (root / "too-large").string(), folder.string()},
          out.string()};
  struct stat target;
  Require(stat(out.c_str(), &target) == 0, "cannot inspect test destination");
  std::set<std::string> offenders;
  injectSizes = true;
  CheckFat32CopySelection(job, target.st_dev, [] {},
      [&](const auto &path, const auto &, const std::string &status, const std::string &detail) {
        Require(status == "incompatible" && detail.find("4,294,967,295 bytes") != detail.npos,
                "unexpected FAT32 check result");
        offenders.insert(path);
      });
  injectSizes = false;
  Require(offenders == std::set<std::string>{(root / "too-large").string(), (folder / "boundary").string()}
              && fs::is_empty(out), "wrong FAT32 blockers or nonempty destination");
  puts("PASS FAT32 metadata fixture: mixed selection, nested inclusive 4 GiB boundary, "
       "maximum allowed and link loop; nothing written");
}
void CopyTimingSample(const fs::path &base) {
  const auto source = base / "payload", out = base / "out";
  fs::create_directories(out);
  const std::string payload(131072, 'x');
  std::ofstream(source, std::ios::binary) << payload;
  const auto job = PrepareTransfer({Action::Copy, {source.string()}, out.string()});
  const auto device = job.expectedDestination.device;
  LoadCopyTimings(); // The harness redirects the settings file into its private fixture.
  Require(RoughCopyTime(device, payload.size()).find("no history") != std::string::npos,
          "borrowed timing before the first delivery");
  int64_t clock = 0;
  Hooks hooks;
  hooks.activeCopyClock = [&] { return clock += 500000; }; // Only the time is controlled.
  auto copied = Run(job, hooks);
  std::ifstream delivered(out / "payload", std::ios::binary);
  Require(copied.completed == 1 && !copied.unusableCopyTiming &&
              copied.deliveredCopyBytes == int64_t(payload.size()) && copied.activeCopyUsecs == 500000 &&
              std::string(std::istreambuf_iterator<char>(delivered), {}) == payload,
          "timing did not describe exactly the delivered bytes");
  RememberCopyTiming(device, copied.deliveredCopyBytes, copied.activeCopyUsecs);
  RememberCopyTiming(device, 8, 1); // Noise cannot overwrite a useful sample.
  Require(RoughCopyTime(device, 4 * payload.size()) == "Rough copy time: 2 s" &&
              RoughCopyTime(device, std::nullopt).find("size unknown") != std::string::npos &&
              RoughCopyTime(device + 1, payload.size()).find("no history") != std::string::npos,
          "size, volume or rate was not respected");
  hooks.copyConflict = [](const auto &) { return Decision::Skip; };
  const auto skipped = Run(job, hooks);
  hooks.proceed = [] { return false; };
  const auto cancelled = Run(job, hooks);
  Require(skipped.skipped == 1 && !skipped.deliveredCopyBytes && !skipped.activeCopyUsecs &&
              cancelled.cancelled && !cancelled.deliveredCopyBytes && !cancelled.activeCopyUsecs,
          "undelivered data produced a timing sample");
  puts("PASS copy time: real verified bytes, controlled active time, distinct mounts, unknown size, skip and cancel");
}
void Fat32CaseAliases(const fs::path &base) {
  const auto a = base / "panel-a", b = base / "panel-b", out = base / "out", tree = a / "tree";
  fs::create_directories(tree / "cover");
  fs::create_directories(tree / "one");
  fs::create_directories(tree / "two");
  fs::create_directories(b);
  fs::create_directories(out);
  std::ofstream(a / "TITLE") << "one";
  std::ofstream(b / "title") << "two";
  std::ofstream(tree / "COVER") << "file and folder alias";
  std::ofstream(tree / "one/Photo") << "different parents";
  std::ofstream(tree / "two/photo") << "different parents";
  std::ofstream(tree / "日Å") << "no Unicode rule";
  std::ofstream(tree / "日å") << "no Unicode rule";
  std::ofstream(out / "Title") << "preexisting";
  struct stat target;
  Require(stat(out.c_str(), &target) == 0, "cannot inspect test destination");
  const Job job{Action::Copy, {(a / "TITLE").string(), tree.string(), (b / "title").string()}, out.string()};
  std::vector<std::string> errors;
  CheckFat32CopySelection(job, target.st_dev, [] {},
      [&](const auto &, const auto &, const std::string &status, const std::string &detail) {
        Require(status == "incompatible", "unexpected status for colliding source names");
        errors.push_back(detail);
      });
  auto reported = [&](const fs::path &src1, const fs::path &dst1, const fs::path &src2, const fs::path &dst2) {
    return std::any_of(errors.begin(), errors.end(), [&](const auto &error) {
      return error.find(src1.string() + " → " + dst1.string()) != error.npos &&
             error.find(src2.string() + " → " + dst2.string()) != error.npos;
    });
  };
  Require(errors.size() == 2 && reported(a / "TITLE", out / "TITLE", b / "title", out / "title") &&
              reported(tree / "COVER", out / "tree/COVER", tree / "cover", out / "tree/cover") &&
              !fs::exists(out / "tree"), "wrong root or nested FAT32 alias report");
  puts("PASS FAT32 name check: both source/target paths, file/folder alias, distinct parents and no Unicode folding");
}
void Fat32RejectedNames(const fs::path &base, bool knownConversion) {
  const auto source = base / "source", folder = source / "set", out = base / "out";
  fs::create_directories(folder / "folder?name");
  fs::create_directory(out);
  std::ofstream(source / "earlier") << "valid";
  std::ofstream(source / "bad:name") << "root";
  std::set<std::string> expected{(source / "bad:name").string(), (folder / "folder?name").string()};
  // Both a selected dangling link and a nested link have names to check.
  // A valid directory link must not pull its unrelated target into the scan.
  fs::create_directory(base / "outside");
  std::ofstream(base / "outside" / "not:in-selection") << "outside";
  fs::create_symlink(base / "missing", source / "bad:link");
  fs::create_directory_symlink(base / "outside", folder / "nested|link");
  fs::create_directory_symlink(base / "outside", folder / "valid-link");
  expected.insert((source / "bad:link").string());
  expected.insert((folder / "nested|link").string());
  auto badFile = [&](const std::string &leaf) {
    const auto path = folder / leaf;
    Require(bool(std::ofstream(path) << "nested"), "cannot create test source");
    expected.insert(path.string());
  };
  for (int byte = 1; byte < 32; ++byte) badFile("x" + std::string(1, char(byte)) + "z");
  for (auto leaf : {"long.extended\x7f", "📷.jpg", "CÖN.txt", "COPY.📷日", "€uro", "CON.é"}) {
    if (knownConversion) badFile(leaf);
    else Require(bool(std::ofstream(folder / leaf) << "unknown"), "cannot create unverified source");
  }
  for (char c : std::string("\\:*?\"<>|")) badFile("a" + std::string(1, c) + "b");
  for (auto leaf : {".profile", "...", ". ", "PRN", "coN.txt", "LPT0.ini", "COM9", "AUX.A_1"})
    badFile(leaf);
  for (auto leaf : {".profile.old", "..name", "CON.longextension", "CON..txt", "CON.a+b", "COM10",
                    "trailing.", "space ", "file[,;+=]", "Nóté", "cön.JPG", "Tromsø", "CÖN.日本", "日\x7f.txt"})
    Require(bool(std::ofstream(folder / leaf) << "valid"), "cannot create near-miss source");
  struct stat target;
  Require(stat(out.c_str(), &target) == 0, "cannot inspect test destination");
  const Job job{Action::Copy, {(source / "earlier").string(), (source / "bad:name").string(),
                              (source / "bad:link").string(), folder.string()}, out.string()};
  std::set<std::string> reported;
  testRevision = knownConversion ? "hrev59866+79 fixture" : "hrev59866+790 fixture";
  CheckFat32CopySelection(job, target.st_dev, [] {},
      [&](const auto &path, const auto &dst, const std::string &status, const std::string &detail) {
        Require(status == "incompatible" && detail.find("Haiku FAT32 rejects this name: ") == 0 &&
                    detail.find(DisplayPathBytes(path) + " → " + DisplayPathBytes(dst)) != detail.npos &&
                    std::none_of(detail.begin(), detail.end(), [](unsigned char c) { return c < 32 || c == 127; }),
                "expected a reason with exact escaped source and destination");
        reported.insert(path);
      });
  testRevision = nullptr;
  Require(reported == expected && fs::is_empty(out), "wrong rejected names or unexpected destination write");
  puts("PASS FAT32 selected and nested rejected names, including link entries without following targets; escaped paths and valid lookalikes");
}
class TransferWindow : public BWindow {
public:
  OperationQueue queue;
  sem_id done = create_sem(0, "transfer done");
  Job request;
  BMessage terminal;
  int64 operation = 0;

  TransferWindow() : BWindow(BRect(0, 0, 600, 300), "Transfer test", B_TITLED_WINDOW, 0),
                     queue(BMessenger(this)) {
    BLayoutBuilder::Group<>(this, B_VERTICAL).Add(queue.View());
    queue.Start();
  }
  ~TransferWindow() { delete_sem(done); }
  void MessageReceived(BMessage *m) override {
    if (m->what == kPrepare) {
      BMessage reply;
      try {
        operation = queue.Enqueue(PrepareTransfer(request));
        reply.AddBool("ok", operation != 0);
      } catch (const std::exception &error) {
        fprintf(stderr, "Window preparation failed: %s\n", error.what());
      }
      m->SendReply(&reply);
    } else if (m->what == kCancelFromWindow) {
      BMessage reply;
      reply.AddBool("ok", queue.CancelOperation(operation));
      m->SendReply(&reply);
    } else if (m->what == kQueueWake) {
      for (const auto &event : queue.TakeEvents()) {
        if (event.what == kJobDone) {
          terminal = event;
          release_sem(done);
        }
      }
    } else {
      BWindow::MessageReceived(m);
    }
  }
};
bool Send(TransferWindow *window, uint32 what) {
  BMessage message(what), reply;
  return BMessenger(window).SendMessage(&message, &reply, timeout, timeout) == B_OK &&
         reply.GetBool("ok", false);
}
void RunCase(TransferWindow *window, const fs::path &base, int count) {
  const auto source = base / "in/set", out = base / "out", protectedFile = out / "set/saved";
  fs::create_directories(source);
  fs::create_directories(protectedFile.parent_path());
  std::ofstream(protectedFile) << "keep";
  auto first = base / "in/first";
  std::ofstream(first) << "first write";
  for (int i = 0; i < count; ++i)
    std::ofstream(source / std::to_string(i)).put('x');
  const Job job{Action::Copy, {first.string(), source.string(), protectedFile.string()}, out.string()};
  window->Lock();
  window->request = job;
  window->Unlock();
  reads = uiOpens = 0;
  CheckTransferOutputTrees(job.sources, job.destination, {});
  Require(reads >= count, "disjoint preflight did not inspect the full merge");
  reads = 0;
  pauseScan = true;
  Require(Send(window, kPrepare), "window did not enqueue disjoint transfer");
  Require(acquire_sem_etc(scanPaused, 1, B_RELATIVE_TIMEOUT, timeout) == B_OK,
          "worker did not pause inside preflight enumeration");
  const bool responsive = Send(window, kCancelFromWindow);
  release_sem(resumeScan);
  Require(responsive, "window did not accept cancellation while preflight was blocked");
  Require(acquire_sem_etc(window->done, 1, B_RELATIVE_TIMEOUT, timeout) == B_OK,
          "cancelled job did not finish");
  window->Lock();
  const bool cancelled = window->terminal.GetBool("cancelled", false);
  window->Unlock();
  Require(cancelled && uiOpens == 0 && reads < count, "preflight was not interrupted on worker");
  std::ofstream(source / "saved") << "different";
  reads = 0;
  Require(Send(window, kPrepare), "window did not enqueue colliding transfer");
  Require(acquire_sem_etc(window->done, 1, B_RELATIVE_TIMEOUT, timeout) == B_OK,
          "colliding transfer did not finish");
  window->Lock();
  const bool refused = !window->terminal.GetBool("complete", true) &&
                       !window->terminal.GetBool("cancelled", true);
  window->Unlock();
  std::string retained;
  std::ifstream(protectedFile) >> retained;
  Require(refused && !fs::exists(out / "first") && !fs::exists(out / "saved") &&
              retained == "keep" && uiOpens == 0 && reads > 0,
          "collision was not refused on the worker before publication");
  printf("PASS %d entries, disjoint and colliding: zero UI tree opens; "
         "window handled Cancel during worker enumeration; no roots published\n", count);
}
}

extern "C" int __real_uname(struct utsname *);
extern "C" int __wrap_uname(struct utsname *os) {
  if (!testRevision) return __real_uname(os);
  *os = {};
  strlcpy(os->sysname, "Haiku", sizeof(os->sysname));
  strlcpy(os->release, "R1~beta6", sizeof(os->release));
  strlcpy(os->version, testRevision, sizeof(os->version));
  return 0;
}
extern "C" int __real_fstatat(int, const char *, struct stat *, int);
extern "C" int __wrap_fstatat(int parent, const char *path, struct stat *st, int flags) {
  int result = __real_fstatat(parent, path, st, flags);
  if (injectSizes && !result && S_ISREG(st->st_mode)) {
    const auto leaf = fs::path(path).filename();
    if (leaf == "too-large") st->st_size = kFat32FileLimit + 2;
    if (leaf == "boundary") st->st_size = kFat32FileLimit + 1;
    if (leaf == "fits") st->st_size = kFat32FileLimit;
  }
  return result;
}
extern "C" DIR *__real_opendir(const char *);
extern "C" dirent *__real_readdir(DIR *);
extern "C" int __real_closedir(DIR *);
extern "C" DIR *__wrap_opendir(const char *path) {
  DIR *dir = __real_opendir(path);
  const std::string_view name(path), suffix("/in/set");
  if (name.size() >= suffix.size() && name.substr(name.size() - suffix.size()) == suffix) {
    watched = dir;
    if (find_thread(nullptr) == uiThread)
      ++uiOpens;
  }
  return dir;
}
extern "C" dirent *__wrap_readdir(DIR *dir) {
  auto entry = __real_readdir(dir);
  if (entry && dir == watched && ++reads == 16 && pauseScan.exchange(false)) {
    release_sem(scanPaused);
    acquire_sem_etc(resumeScan, 1, B_RELATIVE_TIMEOUT, timeout);
  }
  return entry;
}
extern "C" int __wrap_closedir(DIR *dir) {
  if (dir == watched)
    watched = nullptr;
  return __real_closedir(dir);
}

int main() {
  BApplication app("application/x-vnd.Listi-TransferPreflight");
  try {
    const std::string selected = "sftp://FIXTURE:22/%77ork";
    for (auto action : {Action::Copy, Action::Move}) {
      for (auto target : {"sftp://fixture/work", "sftp://fixture/work/sub"}) {
        bool refused = false;
        try {
          PrepareTransfer({action, {"sftp://fixture/document", selected}, target});
        } catch (const std::runtime_error &error) {
          refused = std::string_view(error.what()).find("contains the destination") != std::string_view::npos;
        }
        Require(refused, "overlapping network selection must be refused at submission");
      }
      PrepareTransfer({action, {"sftp://fixture/document", selected}, "sftp://fixture/workcopy"});
    }
    puts("PASS network preflight rejects component overlap, not a shared prefix");
    Fixture fixture;
    BackupDiskIdentifiers();
    CopyTimingSample(fixture.root / "copy-timing");
    Fat32Boundaries(fixture.root / "fat32");
    Fat32CaseAliases(fixture.root / "fat32-names");
    Fat32RejectedNames(fixture.root / "fat32-rejected", true);
    Fat32RejectedNames(fixture.root / "fat32-unverified", false);
    scanPaused = create_sem(0, "preflight paused");
    resumeScan = create_sem(0, "resume preflight");
    auto window = new TransferWindow;
    window->Show();
    uiThread = window->Thread();
    for (int count : {128, 4096})
      RunCase(window, fixture.root / std::to_string(count), count);
    window->Lock();
    window->Quit();
    delete_sem(scanPaused);
    delete_sem(resumeScan);
    return 0;
  } catch (const std::exception &error) {
    fprintf(stderr, "FAIL %s\n", error.what());
    return 1;
  }
}
