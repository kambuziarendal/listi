// SPDX-License-Identifier: MIT
// Opt-in copy benchmark, linked only by native.py. No instrumentation in
// shipped binaries. "queue" submits to the OperationQueue class the window uses;
// "engine" is a diagnostic call to Listi::Run without the queue's hooks.
#include "Common.h"
#include "FileOperation.h"
#include "JobSnapshot.h"
#include "OperationQueue.h"
#include <Application.h>
#include <LayoutBuilder.h>
#include <Node.h>
#include <OS.h>
#include <TypeConstants.h>
#include <Window.h>
#include <atomic>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <filesystem>
#include <fs_attr.h>
#include <iostream>
#include <map>
#include <spawn.h>
#include <stdexcept>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace Listi;

// ---- Counters for calls made by Listi's own objects ------------------------
static std::atomic<bool> measuring{false};
struct Metric {
  std::atomic<long> calls{0}, us{0};
};
static Metric journalSync, fileSync, dirSync, hashing, dataRead, dataWrite, attrRead, attrWrite;
template <class F> static auto Timed(Metric &metric, F call) {
  if (!measuring) return call();
  const bigtime_t start = system_time();
  auto result = call();
  metric.us += system_time() - start;
  ++metric.calls;
  return result;
}
static std::atomic<int> journalFd{-1}; // The recovery record being written.
extern "C" int __real_mkstemp(char *);
extern "C" int __wrap_mkstemp(char *name) {
  const int fd = __real_mkstemp(name);
  if (strstr(name, "/Listi-recovery/")) journalFd = fd;
  return fd;
}
extern "C" int __real_close(int);
extern "C" int __wrap_close(int fd) {
  int expected = fd;
  journalFd.compare_exchange_strong(expected, -1);
  return __real_close(fd);
}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
  struct stat st;
  const bool directory = fstat(fd, &st) == 0 && S_ISDIR(st.st_mode);
  return Timed(directory ? dirSync : fd == journalFd ? journalSync : fileSync, [&] { return __real_fsync(fd); });
}
extern "C" ssize_t __real_read(int, void *, size_t);
extern "C" ssize_t __wrap_read(int fd, void *data, size_t size) {
  return Timed(dataRead, [&] { return __real_read(fd, data, size); });
}
extern "C" ssize_t __real_write(int, const void *, size_t);
extern "C" ssize_t __wrap_write(int fd, const void *data, size_t size) {
  return Timed(dataWrite, [&] { return __real_write(fd, data, size); });
}
extern "C" void __real__ZN5Listi6Sha2566UpdateEPKvm(void *, const void *, size_t);
extern "C" void __wrap__ZN5Listi6Sha2566UpdateEPKvm(void *self, const void *data, size_t size) {
  Timed(hashing, [&] { __real__ZN5Listi6Sha2566UpdateEPKvm(self, data, size); return 0; });
}
extern "C" ssize_t __real__ZNK5BNode8ReadAttrEPKcjlPvm(const BNode *, const char *, type_code, off_t,
                                                       void *, size_t);
extern "C" ssize_t __wrap__ZNK5BNode8ReadAttrEPKcjlPvm(const BNode *node, const char *name, type_code type,
                                                       off_t offset, void *data, size_t size) {
  return Timed(attrRead, [&] { return __real__ZNK5BNode8ReadAttrEPKcjlPvm(node, name, type, offset, data, size); });
}
extern "C" ssize_t __real__ZN5BNode9WriteAttrEPKcjlPKvm(BNode *, const char *, type_code, off_t,
                                                        const void *, size_t);
extern "C" ssize_t __wrap__ZN5BNode9WriteAttrEPKcjlPKvm(BNode *node, const char *name, type_code type,
                                                        off_t offset, const void *data, size_t size) {
  return Timed(attrWrite, [&] { return __real__ZN5BNode9WriteAttrEPKcjlPKvm(node, name, type, offset, data, size); });
}

extern "C" ssize_t __real_fs_write_attr(int, const char *, uint32, off_t, const void *, size_t);
extern "C" ssize_t __wrap_fs_write_attr(int fd, const char *name, uint32 type, off_t offset, const void *data,
                                        size_t size) {
  return Timed(attrWrite, [&] { return __real_fs_write_attr(fd, name, type, offset, data, size); });
}

// ---- Evidence that the engine ran, and with which hooks ---------------------
static std::atomic<int> runCalls{0};
static std::atomic<bool> runReceipt{false}, runPlan{false};
static std::atomic<bigtime_t> runStart{0}, runEnd{0};
extern "C" Result __real__ZN5Listi3RunERKNS_3JobERKNS_5HooksE(const Job &, const Hooks &);
extern "C" Result __wrap__ZN5Listi3RunERKNS_3JobERKNS_5HooksE(const Job &job, const Hooks &hooks) {
  ++runCalls;
  runReceipt = hooks.captureReceipt;
  runPlan = bool(hooks.saveCopyPlan);
  runStart = system_time();
  auto result = __real__ZN5Listi3RunERKNS_3JobERKNS_5HooksE(job, hooks);
  runEnd = system_time();
  return result;
}

// Keep job reports and journals out of the user's settings, on the tested volume.
static std::string settings;
extern "C" BString __wrap__Z12SettingsPathPKc(const char *name) {
  return (settings + "/" + name).c_str();
}

static void Require(bool ok, const std::string &what) {
  if (!ok) throw std::runtime_error(what + ": " + strerror(errno));
}

// ---- Fixture -----------------------------------------------------------------
static const struct timespec kOldTime[2] = {{1600000000, 0}, {1600000000, 0}};
static void MakeFile(const std::string &path, size_t size, unsigned seed) {
  const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644);
  Require(fd >= 0, path);
  std::vector<uint32_t> block(32768);
  uint32_t state = seed * 2654435761u + 1;
  while (size) {
    for (auto &word : block) {
      state ^= state << 13;
      state ^= state >> 17;
      state ^= state << 5;
      word = state;
    }
    const size_t n = std::min(size, block.size() * sizeof(uint32_t));
    Require(write(fd, block.data(), n) == ssize_t(n), path);
    size -= n;
  }
  BNode node(path.c_str());
  const char mime[] = "application/octet-stream";
  const std::string title = "Benchmark item " + std::to_string(seed);
  const int32 number = seed;
  Require(node.WriteAttr("BEOS:TYPE", B_MIME_STRING_TYPE, 0, mime, sizeof(mime)) == sizeof(mime) &&
              node.WriteAttr("bench:title", B_STRING_TYPE, 0, title.c_str(), title.size() + 1) ==
                  ssize_t(title.size() + 1) &&
              node.WriteAttr("bench:number", B_INT32_TYPE, 0, &number, sizeof(number)) == sizeof(number),
          "attributes " + path);
  Require(!futimens(fd, kOldTime) && !close(fd), path);
}

// ---- Read-back -----------------------------------------------------------------
static std::string ReadAll(const std::string &path) {
  const int fd = open(path.c_str(), O_RDONLY);
  Require(fd >= 0, path);
  std::string bytes;
  std::vector<char> buffer(1 << 20);
  ssize_t n;
  while ((n = read(fd, buffer.data(), buffer.size())) > 0) bytes.append(buffer.data(), n);
  Require(n == 0 && !close(fd), path);
  return bytes;
}
static std::map<std::string, std::pair<uint32, std::string>> Attributes(const std::string &path) {
  BNode node(path.c_str());
  Require(node.InitCheck() == B_OK, path);
  std::map<std::string, std::pair<uint32, std::string>> result;
  char name[B_ATTR_NAME_LENGTH];
  while (node.GetNextAttrName(name) == B_OK) {
    attr_info info{};
    Require(node.GetAttrInfo(name, &info) == B_OK, path);
    std::string value(info.size, '\0');
    Require(node.ReadAttr(name, info.type, 0, value.data(), value.size()) == ssize_t(info.size), path);
    result[name] = {info.type, value};
  }
  return result;
}
struct Check {
  long files = 0, bytes = 0, attributes = 0;
  long missing = 0, extra = 0, content = 0, attribute = 0, mode = 0, mtime = 0;
  long Failures() const { return missing + extra + content + attribute + mode + mtime; }
};
// Visits every source file; reading it all also warms the cache before a run.
static void Verify(const std::string &source, const std::string &copy, Check &check) {
  long entries = 0;
  for (const auto &entry : fs::directory_iterator(source)) {
    ++entries;
    const std::string from = entry.path().string(), to = copy + "/" + entry.path().filename().string();
    struct stat a, b;
    Require(!lstat(from.c_str(), &a), from);
    if (lstat(to.c_str(), &b)) { ++check.missing; continue; }
    ++check.files;
    const std::string data = ReadAll(from);
    check.bytes += data.size();
    if (data != ReadAll(to)) ++check.content;
    const auto attributes = Attributes(from);
    check.attributes += attributes.size();
    if (attributes != Attributes(to)) ++check.attribute;
    if (a.st_mode != b.st_mode) ++check.mode;
    if (a.st_mtim.tv_sec != b.st_mtim.tv_sec) ++check.mtime;
  }
  long copied = 0;
  for (const auto &entry : fs::directory_iterator(copy)) {
    (void)entry;
    ++copied;
  }
  check.extra = std::max(0L, copied - (entries - check.missing));
}
static void Warm(const std::string &source) {
  for (const auto &entry : fs::directory_iterator(source)) {
    ReadAll(entry.path().string());
    Attributes(entry.path().string());
  }
}

class QueueWindow : public BWindow {
public:
  OperationQueue *queue = nullptr;
  std::atomic<bigtime_t> done{0};
  std::atomic<bool> complete{false}, asked{false};
  int64 operation = 0;
  QueueWindow() : BWindow(BRect(10, 10, 910, 300), "Listi copy benchmark", B_TITLED_WINDOW, 0) {
    queue = new OperationQueue(BMessenger(this));
    BLayoutBuilder::Group<>(this, B_VERTICAL).Add(queue->View());
    queue->Start();
  }
  ~QueueWindow() { delete queue; }
  void MessageReceived(BMessage *message) override {
    if (message->what != kQueueWake) return BWindow::MessageReceived(message);
    for (auto &event : queue->TakeEvents(false)) {
      queue->PresentEvent(event);
      if (event.what == kConflict) asked = true;
      if (event.what == kJobDone && event.GetInt64("operation", 0) == operation) {
        complete = event.GetBool("complete", false);
        done = system_time();
      }
    }
  }
};

int main(int argc, char **argv) try {
  const std::string command = argc > 1 ? argv[1] : "";
  if (command == "make" && argc == 5) {
    const fs::path root(argv[2]);
    const int count = std::stoi(argv[3]);
    fs::create_directories(root / "small");
    fs::create_directories(root / "large");
    for (int i = 0; i < count; ++i) {
      char name[16];
      snprintf(name, sizeof(name), "f%05d", i);
      MakeFile((root / "small" / name).string(), 4096, i);
    }
    MakeFile((root / "large" / "big.bin").string(), size_t(std::stoul(argv[4])) << 20, 7);
    sync();
    return 0;
  }
  if (argc != 5 || (command != "queue" && command != "engine" && command != "cp"))
    throw std::runtime_error("usage: native make ROOT COUNT MIB | native queue|engine|cp SOURCE EMPTY_DEST SETTINGS");
  const std::string source = fs::canonical(argv[2]).string(), destination = fs::canonical(argv[3]).string();
  settings = fs::canonical(argv[4]).string();
  Require(fs::is_empty(destination), "destination must be empty");
  const std::string copy = destination + "/" + fs::path(source).filename().string();
  BApplication app("application/x-vnd.Listi-CopyBenchmark");
  QueueWindow *window = nullptr;
  if (command == "queue") {
    window = new QueueWindow;
    window->Show();
  }
  Warm(source);
  sync();
  snooze(2000000);
  team_usage_info before{}, after{};
  get_team_usage_info(B_CURRENT_TEAM, B_TEAM_USAGE_SELF, &before);
  measuring = true;
  const bigtime_t start = system_time();
  bigtime_t end = 0;
  std::string summary;
  if (command == "cp") {
    const char *args[] = {"cp", "-a", source.c_str(), destination.c_str(), nullptr};
    pid_t child;
    int status = 0;
    Require(!posix_spawnp(&child, "cp", nullptr, nullptr, const_cast<char **>(args), environ), "spawn cp");
    Require(waitpid(child, &status, 0) == child && WIFEXITED(status) && !WEXITSTATUS(status), "cp failed");
    end = system_time();
  } else if (command == "queue") {
    Job job{Action::Copy, {source}, destination};
    FreezeLocalJob(job, job.destination);
    window->Lock();
    window->operation = window->queue->Enqueue(job);
    window->Unlock();
    while (!window->done && !window->asked && system_time() - start < 1800000000LL) snooze(1000);
    end = window->done;
    if (!end || !window->complete) throw std::runtime_error("queue job did not complete cleanly");
    const auto report = window->queue->Report(window->operation);
    if (report) summary = report->summary;
  } else {
    Hooks hooks;
    hooks.proceed = [] { return true; };
    hooks.progress = [](const std::string &, uint64_t) {};
    hooks.conflict = [](const std::string &) { return Decision::Abort; };
    const auto result = Run({Action::Copy, {source}, destination}, hooks);
    end = system_time();
    if (!result.errors.empty() || result.completed != 1) throw std::runtime_error("engine copy failed");
  }
  measuring = false;
  get_team_usage_info(B_CURRENT_TEAM, B_TEAM_USAGE_SELF, &after);
  const bigtime_t syncStart = system_time();
  sync();
  const bigtime_t synced = system_time() - syncStart;
  Check check;
  Verify(source, copy, check);
  if (window) {
    window->Lock();
    window->Quit();
  }
  std::cout << "{\"wall_ms\":" << (end - start) / 1000. << ",\"sync_ms\":" << synced / 1000.
            << ",\"files\":" << check.files << ",\"bytes\":" << check.bytes
            << ",\"attributes\":" << check.attributes << ",\"missing\":" << check.missing
            << ",\"extra\":" << check.extra << ",\"content_differs\":" << check.content
            << ",\"attributes_differ\":" << check.attribute << ",\"mode_differs\":" << check.mode
            << ",\"mtime_differs\":" << check.mtime;
  if (command != "cp") {
    std::cout << ",\"cpu_ms\":"
              << (after.user_time + after.kernel_time - before.user_time - before.kernel_time) / 1000.
              << ",\"run_calls\":" << runCalls.load() << ",\"capture_receipt\":" << runReceipt.load()
              << ",\"copy_plan\":" << runPlan.load();
    if (command == "queue")
      std::cout << ",\"before_run_ms\":" << (runStart - start) / 1000.
                << ",\"run_ms\":" << (runEnd - runStart) / 1000.
                << ",\"after_run_ms\":" << (end - runEnd) / 1000.;
    const std::pair<const char *, Metric *> metrics[] = {
        {"journal_fsync", &journalSync}, {"file_fsync", &fileSync}, {"dir_fsync", &dirSync}, {"sha256", &hashing}, {"read", &dataRead},
        {"write", &dataWrite}, {"attr_read", &attrRead}, {"attr_write", &attrWrite}};
    for (const auto &[name, metric] : metrics)
      std::cout << ",\"" << name << "_calls\":" << metric->calls.load() << ",\"" << name
                << "_ms\":" << metric->us.load() / 1000.;
    std::string quoted;
    for (char c : summary) quoted += c == '"' || c == '\\' || uint8_t(c) < 32 ? ' ' : c;
    std::cout << ",\"report\":\"" << quoted << "\"";
  }
  std::cout << "}\n";
  return check.Failures() && command != "cp" ? 1 : 0;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
