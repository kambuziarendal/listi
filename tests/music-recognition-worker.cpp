// SPDX-License-Identifier: MIT
// No services, credentials or installed music tools are used by this fixture.
#include "MusicLookupProcess.h"
#include <chrono>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <unistd.h>

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {
void Check(bool condition, const char* text) {
  if (!condition) throw std::runtime_error(text);
  std::cout << "PASS " << text << std::endl;
}
struct Fixture {
  fs::path dir;
  Fixture() {
    char name[] = "/tmp/listi-music-worker-XXXXXX";
    if (!mkdtemp(name)) throw std::runtime_error("create fixture");
    dir = name;
  }
  ~Fixture() { std::error_code ignored; fs::remove_all(dir, ignored); }
};
}

int main() {
  try {
    Fixture fixture;
    const auto helper = fixture.dir / "a helper 'music'.py";
    std::ofstream(helper) << R"PY(import json, os, subprocess, sys, time
from pathlib import Path
root = Path(__file__).parent
request = json.load(sys.stdin)
assert len(sys.argv) == 1
if request["client"] == "private fixture marker":
    assert request["user"] == "optional fixture marker"
    assert request["paths"] == ['/tmp/Björk "entrance".flac']
    sys.stdout.write('reply via private channel')
elif request["client"] == "cancel":
    child = """import fcntl, sys, time
from pathlib import Path
root = Path(sys.argv[1])
with (root / 'lock').open('w') as handle:
    fcntl.lockf(handle, fcntl.LOCK_EX)
    (root / 'ready').touch()
    time.sleep(10)
"""
    subprocess.run([sys.executable, "-I", "-c", child, str(root)])
elif request["client"] == "large":
    sys.stdout.write('z' * (4 * 1024 * 1024 + 1))
else:
    print('fixture service error')
    sys.exit(3)
)PY";
#ifdef __HAIKU__
    const std::string python = "/boot/system/bin/python3";
#else
    const std::string python = "/usr/bin/python3";
#endif
    std::atomic<bool> cancel{false};
    const auto normal = Listi::RunMusicLookup(python, helper,
        R"({"paths":["/tmp/Björk \"entrance\".flac"],"client":"private fixture marker","user":"optional fixture marker"})",
        cancel);
    Check(normal.successful && normal.json == "reply via private channel",
          "private JSON with UTF-8 and quotes; no paths or keys in helper argv");
    const auto error = Listi::RunMusicLookup(python, helper, R"({"client":"error"})", cancel);
    Check(!error.successful && error.json == "fixture service error\n", "nonzero exit retained");
    std::string diagnostic;
    try { Listi::RunMusicLookup(python, helper, R"({"client":"large"})", cancel); }
    catch (const std::exception& e) { diagnostic = e.what(); }
    Check(diagnostic.find("fewer tracks") != std::string::npos, "oversized response rejected");
    std::chrono::steady_clock::time_point requested;
    std::thread interrupt([&] {
      const auto deadline = std::chrono::steady_clock::now() + 8s;
      while (!fs::exists(fixture.dir / "ready") && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(10ms);
      requested = std::chrono::steady_clock::now();
      cancel = true;
    });
    diagnostic.clear();
    try { Listi::RunMusicLookup(python, helper, R"({"client":"cancel"})", cancel); }
    catch (const std::exception& e) { diagnostic = e.what(); }
    interrupt.join();
    const auto latency = std::chrono::steady_clock::now() - requested;
    Check(fs::exists(fixture.dir / "ready") && diagnostic.find("cancelled") != std::string::npos,
          "cancelled a running lookup after its child decoder acquired the fixture lock");
    std::cout << "Cancellation returned in "
              << std::chrono::duration_cast<std::chrono::milliseconds>(latency).count() << " ms\n";
    Check(latency < 2s, "returned on cancellation, not the decoder's natural exit");
    const auto lock = open((fixture.dir / "lock").c_str(), O_RDWR);
    struct flock claim{};
    claim.l_type = F_WRLCK;
    claim.l_whence = SEEK_SET;
    bool released = false;
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (lock >= 0 && std::chrono::steady_clock::now() < deadline && !released) {
      released = fcntl(lock, F_SETLK, &claim) == 0;
      if (!released) std::this_thread::sleep_for(10ms);
    }
    if (lock >= 0) close(lock);
    Check(released, "cancellation stopped the decoder, not only its parent");
    // The access check passes, but the truncated ELF header cannot be executed.
    const auto invalid = fixture.dir / "broken-python";
    std::ofstream(invalid) << "\177ELF";
    fs::permissions(invalid, fs::perms::owner_all);
    cancel = false;
    diagnostic.clear();
    try { Listi::RunMusicLookup(invalid, helper, "{}", cancel); }
    catch (const std::exception& e) { diagnostic = e.what(); }
    Check(diagnostic.find("Could not start") != std::string::npos,
          "exec failure reported separately from a helper exit");
    return 0;
  } catch (const std::exception& e) {
    std::cerr << "FAIL " << e.what() << std::endl;
    return 1;
  }
}
