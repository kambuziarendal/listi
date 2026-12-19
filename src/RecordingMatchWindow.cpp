// SPDX-License-Identifier: MIT
#include "PluginLoader.h"
#include "RecordingMatchWindow.h"
#include "AdaptiveScrollView.h"
#include "MusicHelperPath.h"
#include "MusicRecognitionReply.h"
#include "RecordingSimilarity.h"
#include "ThemeTextView.h"
#include <Button.h>
#include <Json.h>
#include <JsonMessageWriter.h>
#include <LayoutBuilder.h>
#include <Messenger.h>
#include <Window.h>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <strings.h>
#include <thread>
#include <Catalog.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RecordingMatchWindow"


namespace Listi {
namespace {
constexpr uint32 kMatchDone = 'rmdn';
using Print = std::shared_ptr<const AcousticPrint>;
struct CachedPrint {
  std::string stamp;
  Print print;
};
std::mutex cacheLock;
std::map<std::string, CachedPrint> cache;

std::vector<Print> Decode(const std::vector<MusicSource>& missing, const std::atomic<bool>& cancelled) {
  auto reply = RunMusicLookup("/boot/system/bin/python3", MusicHelperPath("listi-recording-match.py"),
                              MusicRequest(missing, "", ""), cancelled);
  BMessage rows;
  if (BJson::Parse(reply.json.data(), reply.json.size(), rows) != B_OK)
    throw std::runtime_error("Could not read local fingerprint results.");
  if (rows.what == B_JSON_MESSAGE_WHAT_OBJECT && std::string(rows.GetString("status", "")) == "error") {
    const char* message = rows.GetString("message", "");
    if (*message) throw std::runtime_error(message);
  }
  if (!reply.successful || rows.what != B_JSON_MESSAGE_WHAT_ARRAY ||
      size_t(rows.CountNames(B_ANY_TYPE)) != missing.size())
    throw std::runtime_error("Could not read local fingerprint results.");
  std::vector<Print> decoded;
  for (size_t i = 0; i < missing.size(); ++i) {
    BMessage row, words;
    if (rows.FindMessage(std::to_string(i).c_str(), &row) != B_OK)
      throw std::runtime_error("Incomplete fingerprint results.");
    Print result;
    if (row.FindMessage("words", &words) == B_OK) {
      auto fp = std::make_shared<AcousticPrint>();
      fp->format = row.GetString("format", "");
      if (fp->format.empty()) throw std::runtime_error("Missing fingerprint format.");
      fp->seconds = row.GetDouble("duration", 0);
      const int32 count = words.CountNames(B_ANY_TYPE);
      if (count < 24 || count > 1024 || !std::isfinite(fp->seconds) || fp->seconds <= 0)
        throw std::runtime_error("Invalid local fingerprint.");
      for (int32 j = 0; j < count; ++j) {
        const double n = words.GetDouble(std::to_string(j).c_str(), -1);
        if (!(n >= 0 && n <= UINT32_MAX && std::floor(n) == n))
          throw std::runtime_error("Invalid local fingerprint data.");
        fp->words.push_back(uint32_t(n));
      }
      result = std::move(fp);
    }
    decoded.push_back(std::move(result));
  }
  return decoded;
}

// These suffixes each allow just one format in the fingerprint helper.
bool OnlyOnePossibleFormat(const std::vector<MusicSource>& sources) {
  const auto first = std::filesystem::path(sources.front().path).extension().string();
  for (const char* suffix : {".flac", ".mp3", ".opus", ".m4a", ".aac", ".wav"}) {
    if (strcasecmp(first.c_str(), suffix) == 0)
      return std::all_of(sources.begin() + 1, sources.end(), [&](const MusicSource& source) {
        return strcasecmp(std::filesystem::path(source.path).extension().c_str(), suffix) == 0;
      });
  }
  // Ogg and OGA may contain either Vorbis or Opus, even with identical suffixes.
  return false;
}

std::string Compare(const std::vector<std::string>& paths, const std::atomic<bool>& cancelled) {
  const auto sources = ExpandMusicSelection(paths, [&] { return cancelled.load(); });
  std::vector<std::string> names;
  if (sources.size() < 2 || OnlyOnePossibleFormat(sources)) return "Select tracks in at least two different audio formats.";
  for (const auto& source : sources) {
    const auto path = std::filesystem::path(source.path);
    auto name = path.filename().string();
    for (char& c : name)
      if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f) c = '?';
    names.push_back(std::move(name));
  }
  std::vector<Print> prints(sources.size());
  std::vector<MusicSource> missing;
  std::vector<size_t> indices;
  {
    std::lock_guard<std::mutex> guard(cacheLock);
    for (size_t i = 0; i < sources.size(); ++i) {
      const auto found = cache.find(sources[i].path);
      if (found != cache.end() && found->second.stamp == sources[i].stamp)
        prints[i] = found->second.print;
      else {
        indices.push_back(i);
        missing.push_back(sources[i]);
      }
    }
  }
  if (!missing.empty()) {
    auto decoded = Decode(missing, cancelled);
    for (size_t j = 0; j < indices.size(); ++j)
      prints[indices[j]] = std::move(decoded[j]);
  }

  size_t matches = 0, compared = 0;
  std::string pairs, skipped;
  for (size_t i = 0; i < sources.size(); ++i) {
    if (cancelled) throw std::runtime_error("Cancelled.");
    if (!prints[i]) {
      skipped += names[i] + "\n";
      continue;
    }
    for (size_t j = i + 1; j < sources.size(); ++j) {
      if (!prints[j] || prints[i]->format == prints[j]->format) continue;
      ++compared;
      if (PossibleRecordingMatch(*prints[i], *prints[j])) {
        ++matches;
        if (matches <= 100)
          pairs += names[i] + "  ↔  " + names[j] + "\n";
      }
    }
  }
  // Do not present results from an old revision or a partial folder snapshot.
  const auto current = ExpandMusicSelection(paths, [&] { return cancelled.load(); });
  if (current.size() != sources.size())
    throw std::runtime_error("The selection changed. Compare it again.");
  for (size_t i = 0; i < sources.size(); ++i)
    if (current[i].path != sources[i].path || current[i].stamp != sources[i].stamp)
      throw std::runtime_error("A selected track changed. Compare it again.");
  {
    std::lock_guard<std::mutex> guard(cacheLock);
    for (size_t i : indices) {
      if (!prints[i]) continue;
      if (cache.size() >= 256 && cache.find(sources[i].path) == cache.end())
        cache.erase(cache.begin());
      cache[sources[i].path] = {sources[i].stamp, prints[i]};
    }
  }
  std::string text = matches ? "Possible recordings of the same performance: " +
                               std::to_string(matches) + "\n" + pairs :
                               "No possible cross-format recording matches found.\n";
  if (!compared) text = skipped.empty() ? "Select tracks in at least two different audio formats.\n"
                                         : "No cross-format pair had two usable fingerprints.\n";
  if (matches > 100) text += "(First 100 pairs shown.)\n";
  if (!skipped.empty()) text += "\nFingerprint unavailable or insufficient:\n" + skipped;
  text += "\nCompared locally. Fingerprints reused: " + std::to_string(sources.size() - missing.size()) +
          ".\nThese are not byte-identical duplicate results. No files were changed.";
  return text;
}

class RecordingMatchWindow final : public BWindow {
  std::shared_ptr<std::atomic<bool>> cancelled = std::make_shared<std::atomic<bool>>(false);
  ThemeTextView* report;
public:
  explicit RecordingMatchWindow(std::vector<std::string> paths)
      : BWindow(BRect(0, 0, 565, 300), B_TRANSLATE("Listi: Possible recording matches"), B_TITLED_WINDOW,
                B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE) {
    report = new ThemeTextView("recording results", B_DOCUMENT_BACKGROUND_COLOR, B_DOCUMENT_TEXT_COLOR);
    report->MakeEditable(false);
    report->MakeSelectable(true);
    report->SetWordWrap(true);
    report->SetText(B_TRANSLATE("Comparing local acoustic fingerprints…"));
    auto* scroll = new AdaptiveScrollView("recording scroll", report, false);
    scroll->SetExplicitMinSize(BSize(320, 130));
    BLayoutBuilder::Group<>(this, B_VERTICAL).SetInsets(B_USE_WINDOW_INSETS).Add(scroll)
        .AddGroup(B_HORIZONTAL).AddGlue()
        .Add(new BButton("close", B_TRANSLATE("Close"), new BMessage(B_QUIT_REQUESTED))).End();
    CenterOnScreen();
    std::thread([paths = std::move(paths), stop = cancelled, target = BMessenger(this)] {
      std::string text;
      try { text = Compare(paths, *stop); }
      catch (const std::exception& error) { text = error.what(); }
      if (!stop->load()) {
        BMessage done(kMatchDone);
        done.AddString("result", text.c_str());
        target.SendMessage(&done);
      }
    }).detach();
  }
  ~RecordingMatchWindow() override { cancelled->store(true); }
  void MessageReceived(BMessage* message) override {
    if (message->what == kMatchDone)
      report->SetText(message->GetString("result", "Comparison failed."));
    else
      BWindow::MessageReceived(message);
  }
};
}
void OpenRecordingMatchWindow(std::vector<std::string> paths) {
  if (!MediaPlugin()) return;
  (new RecordingMatchWindow(std::move(paths)))->Show();
}
}
