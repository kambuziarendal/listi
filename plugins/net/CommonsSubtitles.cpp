// SPDX-License-Identifier: MIT
#include "SubtitleProvider.h"
#include "PlainUtf8.h"
#include <Json.h>
#include <JsonMessageWriter.h>
#include <algorithm>
#include <set>
#include <stdexcept>

namespace ListiNet {
using Listi::ValidPlainUtf8;
namespace {
constexpr char api[] = "https://commons.wikimedia.org/w/api.php?";
constexpr char timedText[] = "TimedText:";

bool ValidTitle(const std::string& title) {
  return !title.empty() && title.size() <= 255 && ValidPlainUtf8(title) &&
      title != "." && title != ".." && title.find_first_not_of(' ') != std::string::npos &&
      title.find_first_of("/\\:\r\n\t#[]{}|<>") == std::string::npos;
}

std::string CommonsTitle(const std::string& input) {
  std::string title = input.compare(0, 5, "File:") == 0 ? input.substr(5) : input;
  if (!ValidTitle(title)) throw std::runtime_error("Enter a Commons title, not a path or URL.");
  return title;
}

BMessage Query(const std::string& parameters) {
  const auto body = SubtitleGet(std::string(api) + "action=query&format=json&formatversion=2&" +
                                parameters, 256 * 1024);
  BMessage response;
  if (BJson::Parse(body.data(), body.size(), response) != B_OK || response.HasMessage("error"))
    throw std::runtime_error("Commons could not return the requested title information.");
  return response;
}

BMessage Entries(const BMessage& response, const char* name) {
  BMessage query, items;
  if (response.FindMessage("query", &query) != B_OK || query.FindMessage(name, &items) != B_OK ||
      items.what != B_JSON_MESSAGE_WHAT_ARRAY)
    throw std::runtime_error("Commons returned an incomplete title listing.");
  return items;
}

BMessage Page(const BMessage& items, int32 index) {
  BMessage page;
  if (items.FindMessage(std::to_string(index).c_str(), &page) != B_OK)
    throw std::runtime_error("Invalid Commons page information.");
  return page;
}

std::string FileFromTrack(const std::string& page, const std::string& language) {
  const size_t prefix = sizeof(timedText) - 1;
  const std::string suffix = "." + language + ".";
  if (page.compare(0, prefix, timedText) != 0 || page.size() <= prefix + suffix.size() + 3)
    return {};
  const auto format = page.substr(page.size() - 3);
  const size_t end = page.size() - 3 - suffix.size();
  if ((format != "srt" && format != "vtt") || page.compare(end, suffix.size(), suffix) != 0)
    return {};
  const auto file = page.substr(prefix, end - prefix);
  return ValidTitle(file) ? file : "";
}

// Commons normalizes underscores to spaces and capitalizes the initial letter.
std::string ComparableTitle(std::string title) {
  std::replace(title.begin(), title.end(), '_', ' ');
  if (!title.empty() && title.front() >= 'a' && title.front() <= 'z') title.front() -= 'a' - 'A';
  return title;
}

bool BokmalTrack(const BMessage& track, std::string file) {
  if (std::string(track.GetString("srclang", "")) != "nb" ||
      std::string(track.GetString("kind", "")) != "subtitles" ||
      std::string(track.GetString("type", "")) != "text/vtt") return false;
  // Match the source as data only. Never visit a URL supplied in metadata.
  const std::string url = track.GetString("src", "");
  if (url.compare(0, sizeof(api) - 1, api) != 0) return false;
  std::set<std::string> parameters;
  size_t start = sizeof(api) - 1;
  while (start < url.size()) {
    const auto end = url.find('&', start);
    if (!parameters.insert(url.substr(start, end - start)).second) return false;
    if (end == std::string::npos) break;
    start = end + 1;
  }
  parameters.erase("origin=%2A");
  const auto spaced = "title=" + SubtitleEncode("File:" + file);
  std::replace(file.begin(), file.end(), ' ', '_');
  if (!parameters.erase(spaced) && !parameters.erase("title=" + SubtitleEncode("File:" + file)))
    return false;
  return parameters == std::set<std::string>{"action=timedtext", "lang=no", "trackformat=vtt"};
}

// The .no page alone does not establish Bokmål. Match the exact local file
// and its advertised nb track to the actual no TimedText resource.
std::vector<std::string> ConfirmBokmal(const std::vector<std::string>& candidates) {
  if (candidates.empty()) return {};
  std::string files;
  for (const auto& file : candidates) {
    if (!files.empty()) files += '|';
    files += "File:" + file;
  }
  const auto pages = Entries(Query("prop=videoinfo&viprop=timedtext&titles=" + SubtitleEncode(files)), "pages");
  std::vector<std::string> confirmed;
  for (int32 i = 0; i < pages.CountNames(B_ANY_TYPE); ++i) {
    const auto page = Page(pages, i);
    const std::string title = page.GetString("title", "");
    if (page.GetDouble("ns", -1) != 6 || title.compare(0, 5, "File:") != 0 ||
        std::string(page.GetString("imagerepository", "")) != "local") continue;
    const auto file = title.substr(5);
    const auto candidate = std::find_if(candidates.begin(), candidates.end(),
        [&](const std::string& name) { return ComparableTitle(name) == ComparableTitle(file); });
    if (candidate == candidates.end()) continue;
    BMessage versions, version, tracks;
    if (page.FindMessage("videoinfo", &versions) != B_OK || versions.what != B_JSON_MESSAGE_WHAT_ARRAY ||
        versions.FindMessage("0", &version) != B_OK || version.FindMessage("timedtext", &tracks) != B_OK ||
        tracks.what != B_JSON_MESSAGE_WHAT_ARRAY) continue;
    for (int32 n = 0; n < tracks.CountNames(B_ANY_TYPE); ++n) {
      if (BokmalTrack(Page(tracks, n), file)) {
        confirmed.push_back(*candidate);
        break;
      }
    }
  }
  return confirmed;
}

std::string SourcePage(const std::string& file, const std::string& language) {
  // The provider converts a current subtitle page to WebVTT. Verify the real
  // page for attribution; a guessed URL, missing page or redirect isn't enough.
  const std::string stem = std::string(timedText) + file + "." + language + ".";
  auto items = Entries(Query("prop=info&titles=" + SubtitleEncode(stem + "srt|" + stem + "vtt")), "pages");
  std::string source;
  for (int32 i = 0; i < items.CountNames(B_ANY_TYPE); ++i) {
    const auto page = Page(items, i);
    if (page.HasBool("missing") || page.HasBool("invalid") || page.HasBool("redirect") ||
        page.GetDouble("ns", -1) != 102) continue;
    const std::string name = page.GetString("title", "");
    if (ComparableTitle(FileFromTrack(name, language)) != ComparableTitle(file))
      throw std::runtime_error("Commons returned a different subtitle title.");
    if (!source.empty())
      throw std::runtime_error("Commons reports more than one subtitle source for this title and language.");
    source = name;
  }
  return source;
}
}

std::vector<std::string> FindCommonsTitles(const std::string& titlePrefix, const std::string& language) {
  const auto lang = SubtitleLanguage(language);
  const auto prefix = CommonsTitle(titlePrefix);
  const auto query = "list=allpages&apnamespace=102&apfilterredir=nonredirects&aplimit=100&apprefix=" +
                     SubtitleEncode(prefix);
  std::vector<std::string> titles;
  std::vector<std::string> aliases;
  bool moreAliases = false;
  std::string next;
  for (int batch = 0; batch < 3; ++batch) {
    const auto response = Query(query + next);
    auto items = Entries(response, "allpages");
    for (int32 i = 0; i < items.CountNames(B_ANY_TYPE); ++i) {
      const auto page = Page(items, i);
      if (page.GetDouble("ns", -1) != 102) continue;
      const auto file = FileFromTrack(page.GetString("title", ""), lang);
      if (!file.empty() && std::find(titles.begin(), titles.end(), file) == titles.end())
        titles.push_back(file);
      if (lang == "nb") {
        const auto candidate = FileFromTrack(page.GetString("title", ""), "no");
        if (!candidate.empty() && std::find(aliases.begin(), aliases.end(), candidate) == aliases.end()) {
          if (aliases.size() < 12) aliases.push_back(candidate);
          else moreAliases = true;
        }
      }
      if (titles.size() == 12) return titles;
    }
    BMessage continuation;
    if (response.FindMessage("continue", &continuation) != B_OK) { next.clear(); break; }
    const std::string token = continuation.GetString("apcontinue", "");
    const std::string cursor = continuation.GetString("continue", "");
    if (token.empty() || cursor.empty() || token.size() > 1024 || cursor.size() > 128)
      throw std::runtime_error("Commons returned an invalid title continuation.");
    next = "&apcontinue=" + SubtitleEncode(token) + "&continue=" + SubtitleEncode(cursor);
  }
  for (const auto& file : ConfirmBokmal(aliases)) {
    if (std::find(titles.begin(), titles.end(), file) == titles.end()) titles.push_back(file);
    if (titles.size() == 12) break;
  }
  if (titles.empty() && (!next.empty() || moreAliases))
    throw std::runtime_error("Too many Commons pages matched. Enter a more specific title.");
  return titles;
}

std::string FetchCommonsVtt(const std::string& commonsFileTitle, const std::string& language) {
  auto lang = SubtitleLanguage(language);
  const auto title = CommonsTitle(commonsFileTitle);
  auto page = SourcePage(title, lang);
  if (page.empty() && lang == "nb" && !ConfirmBokmal({title}).empty()) {
    lang = "no";
    page = SourcePage(title, lang);
  }
  if (page.empty()) throw std::runtime_error("No Commons subtitle page for that title and language.");
  const auto file = FileFromTrack(page, lang);
  auto body = SubtitleGet(std::string(api) + "action=timedtext&trackformat=vtt&title=" +
      SubtitleEncode("File:" + file) + "&lang=" + SubtitleEncode(lang), 1024 * 1024);
  ValidateSubtitleVtt(body);
  const auto encoded = SubtitleEncode(page);
  const auto note =
      "NOTE Subtitle text by Wikimedia Commons contributors. Converted to WebVTT by Commons.\n"
      "Source: https://commons.wikimedia.org/wiki/" + encoded +
      "\nContributors and history: https://commons.wikimedia.org/w/index.php?title=" + encoded +
      "&action=history\nCommons text license: https://creativecommons.org/licenses/by-sa/4.0/\n"
      "See the source page for credits and any separate terms for the work.\n\n";
  // The validated header ends with a blank line (LF or CRLF); keep the cues.
  body.insert(body.find('\n', body.find('\n') + 1) + 1, note);
  ValidateSubtitleVtt(body);
  return body;
}
}
