// SPDX-License-Identifier: MIT
#include "MusicLookupProcess.h"
#include "RecordingMatchWindow.h"
#include <Application.h>
#include <TextView.h>
#include <Window.h>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace fs = std::filesystem;
static std::atomic<int> decodes{0};
static std::atomic<bool> missingTool{true};

extern "C" Listi::MusicLookupReply __wrap__ZN5Listi14RunMusicLookupERKSsS1_S1_RKSt6atomicIbE(
    const std::string&, const std::string& helper, const std::string& request,
    const std::atomic<bool>&) {
  assert(helper.find("listi-recording-match.py") != std::string::npos);
  if (missingTool)
    return {R"json({"status":"error","message":"Install Chromaprint (fpcalc) from HaikuDepot to compare recordings."})json", false};
  ++decodes;
  // ExpandMusicSelection sorts filenames in an album folder. An invalid
  // recording must never be cached, and a changed track must be decoded anew.
  std::string json = "[";
  for (const auto* name : {"A.flac", "B.mp3", "C.flac", "D.mp3"}) {
    if (request.find(name) == std::string::npos) continue;
    if (json.size() > 1) json += ',';
    if (std::string(name) == "D.mp3") { json += "{}"; continue; }
    const bool other = std::string(name) == "C.flac" || (name[0] == 'B' && decodes == 3);
    json += std::string("{\"format\":\"") + (name[0] == 'B' ? "MP3" : "FLAC") +
            "\",\"duration\":24.0,\"words\":[";
    for (uint32_t i = 0; i < 64; ++i) {
      if (i) json += ',';
      const uint32_t original = i * 2654435761u;
      json += std::to_string(other ? ~original : (name[0] == 'B' ? original ^ 1u : original));
    }
    json += "]}";
  }
  return {json + "]", true};
}

static std::string Compare(BApplication& app, const std::vector<std::string>& paths) {
  Listi::OpenRecordingMatchWindow(paths);
  BWindow* window = app.WindowAt(0);
  assert(window);
  for (int i = 0; i < 500; ++i) {
    assert(window->Lock());
    auto* view = dynamic_cast<BTextView*>(window->FindView("recording results"));
    assert(view);
    const std::string result = view->Text();
    if (result.find("Comparing local") == std::string::npos) {
      window->Quit();
      return result;
    }
    window->Unlock();
    snooze(10000);
  }
  fprintf(stderr, "Timed out waiting for recording comparison\n");
  _exit(1);
}

int main() {
  BApplication app("application/x-vnd.Listi-recording-match-test");
  char scratch[] = "/tmp/listi-recording-match-XXXXXX";
  assert(mkdtemp(scratch));
  const fs::path dir = fs::canonical(scratch);
  const std::vector<std::string> folder{dir.string()};
  for (const auto* name : {"A.flac", "B.mp3", "C.flac", "D.mp3"})
    std::ofstream(dir / name) << "synthetic test file";
  const auto coldFlac = Compare(app, {(dir / "A.flac").string(), (dir / "C.flac").string()});
  assert(coldFlac.find("at least two different audio formats") != std::string::npos);
  assert(decodes == 0);
  const auto failure = Compare(app, folder);
  assert(failure == "Install Chromaprint (fpcalc) from HaikuDepot to compare recordings.");
  missingTool = false;
  const auto first = Compare(app, folder);
  assert(first.find("same performance: 1") != std::string::npos);
  assert(first.find("A.flac  ↔  B.mp3") != std::string::npos);
  assert(first.find("C.flac") == std::string::npos);
  assert(first.find("insufficient:\nD.mp3") != std::string::npos);
  assert(first.find("reused: 0") != std::string::npos && decodes == 1);
  const auto second = Compare(app, folder);
  assert(second.find("A.flac  ↔  B.mp3") != std::string::npos);
  assert(second.find("reused: 3") != std::string::npos && decodes == 2);

  std::ofstream(dir / "B.mp3", std::ios::app) << " replacement recording";
  const auto changed = Compare(app, folder);
  assert(changed.find("A.flac") == std::string::npos);
  assert(changed.find("B.mp3  ↔  C.flac") != std::string::npos);
  assert(changed.find("reused: 2") != std::string::npos && decodes == 3);

  const auto sameFormat = Compare(app, {(dir / "A.flac").string(), (dir / "C.flac").string()});
  assert(sameFormat.find("at least two different audio formats") != std::string::npos && decodes == 3);
  const auto unavailable = Compare(app, {(dir / "A.flac").string(), (dir / "D.mp3").string()});
  assert(unavailable.find("No cross-format pair had two usable fingerprints") != std::string::npos);
  fs::remove_all(dir);
  puts("PASS possible pair, negative control, unavailable audio, reuse, invalidation and single-format selection");
}
