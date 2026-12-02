// SPDX-License-Identifier: MIT
#include "SubtitleDownload.h"
#include <deque>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace Listi;
using Names = std::vector<std::string>;

void Check(bool ok, const char *why) {
  if (!ok) throw std::logic_error(why);
}

// Only the transport is replaced. Every expected request must be consumed,
// and an unexpected request cannot count as the expected provider rejection.
struct Reply { std::string addressPart, body; };
std::deque<Reply> pending;
void Serve(std::initializer_list<Reply> replies) {
  Check(pending.empty(), "The provider skipped an expected HTTP request.");
  pending = replies;
}
template<class Call> void Refuses(Call call) {
  try { call(); }
  catch (const std::runtime_error &) { return; }
  throw std::logic_error("The provider accepted an invalid response or selection.");
}

const std::string vtt = "WEBVTT\n\n00:00:01.250 --> 00:00:02.750\nHola, mundo.\n";
const std::string srt = "1\r\n00:00:01,250 --> 00:00:02,750\r\nHola, mundo.\r\n";

void Commons() {
  const Reply first{"apprefix=Film", R"({"query":{"allpages":[
    {"ns":102,"title":"TimedText:Film One.webm.es.srt"},
    {"ns":102,"title":"TimedText:Film One.webm.en.srt"}]},
    "continue":{"apcontinue":"Film Two","continue":"-||"}})"};
  const Reply next{"apcontinue=Film%20Two", R"({"query":{"allpages":[
    {"ns":102,"title":"TimedText:Film One.webm.es.vtt"},
    {"ns":102,"title":"TimedText:Film Two.ogv.es.srt"}]}})"};
  Serve({first, next});
  Check(FindCommonsTitles("Film", "es") == Names{"Film One.webm", "Film Two.ogv"},
        "Commons must filter languages and deduplicate across pages.");

  Serve({{"list=allpages", R"({"query":{"allpages":"not an array"}})"}});
  Refuses([] { FindCommonsTitles("Film", "es"); });
  const Reply source{"prop=info", R"({"query":{"pages":[
    {"ns":102,"title":"TimedText:Film One.webm.es.srt"}]}})"};
  const std::string download = "trackformat=vtt&title=File%3AFilm%20One.webm&lang=es";
  const auto fetch = [] { return FetchCommonsVtt("Film One.webm", "es"); };
  Serve({source, {download, vtt}});
  auto actual = fetch();
  ValidateSubtitleVtt(actual);
  Check(actual.find(vtt.substr(8)) != actual.npos &&
        actual.find("TimedText%3AFilm%20One.webm.es.srt") != actual.npos &&
        actual.find("creativecommons.org/licenses/by-sa/4.0/") != actual.npos,
        "Commons must keep actual cues and identify the subtitle page and license.");
  Serve({source, {download, "<html>Unavailable</html>"}});
  Refuses(fetch);
  Serve({{"prop=info", R"({"query":{"pages":[
    {"ns":102,"title":"TimedText:Unrelated film.webm.es.srt"}]}})"}});
  Refuses(fetch);
}

const std::string metadataUrl = "https://archive.org/metadata/fixture";
const std::string trackUrl = "https://archive.org/download/fixture/Film_es.srt";
const std::string license = "https://creativecommons.org/licenses/by/3.0/";
const std::string srtHash = "ab9f138930b4c7417ff8c2154a6bce53687abdb4";

std::string Inventory(const std::string &rights = license, const std::string &size = "48",
                      const std::string &sha1 = srtHash) {
  return R"({"metadata":{"identifier":"fixture","title":"Example","creator":["A","B"],
    "language":"en","licenseurl":")" + rights + R"("},"files":[
    {"name":"Film_es.srt","source":"original","format":"SubRip","size":")" + size +
    R"(","sha1":")" + sha1 + R"("},
    {"name":"Other.es.vtt","source":"original","format":"Web Video Text Tracks","size":"51",
     "sha1":"4534bb241aef7f04ed7d29c885ce7ad230596145"},
    {"name":"Derived.es.srt","source":"derivative","format":"SubRip","size":"48",
     "sha1":"ab9f138930b4c7417ff8c2154a6bce53687abdb4"}]})";
}

void Archive() {
  const Reply listing{metadataUrl, Inventory()};
  Serve({listing});
  Check(FindArchiveSubtitles("fixture", "es") == Names{"Film_es.srt", "Other.es.vtt"},
        "Keep both explicit originals, not derivatives.");
  Serve({listing});
  Check(FindArchiveSubtitles("fixture", "en").empty(), "Item language is not subtitle language.");
  Serve({listing});
  Refuses([] { FetchArchiveVtt("fixture", "", "es"); });
  Serve({listing});
  Refuses([] { FetchArchiveVtt("fixture", "Film_es.srt", "en"); });
  const auto fetch = [] { return FetchArchiveVtt("fixture", "Film_es.srt", "es"); };
  Serve({listing, {trackUrl, srt}});
  auto actual = fetch();
  ValidateSubtitleVtt(actual);
  Check(actual.find(vtt.substr(8)) != actual.npos && actual.find(trackUrl) != actual.npos &&
        actual.find(license) != actual.npos && actual.find("A; B") != actual.npos,
        "IA must retain timings, cue punctuation and credits in the converted SRT.");
  Serve({listing, {"download/fixture/Other.es.vtt", vtt}});
  Check(FetchArchiveVtt("fixture", "Other.es.vtt", "es").find(vtt.substr(8)) != std::string::npos,
        "An original VTT must retain its cue unchanged.");
  Serve({{metadataUrl, Inventory("https://unknown.invalid/")}});
  Refuses(fetch);
  Serve({{metadataUrl, Inventory(license, "49")}, {trackUrl, srt}});
  Refuses(fetch);
  Serve({{metadataUrl, Inventory(license, "48", std::string(40, '0'))}, {trackUrl, srt}});
  Refuses(fetch);
}
} // namespace

// GNU ld --wrap uses the x86_64 Haiku libstdc++ ABI; see run-native-audit.py.
extern "C" std::string __wrap__ZN5Listi11SubtitleGetERKSsmm(
    const std::string &url, size_t limit, size_t timeoutSeconds) {
  Check(!pending.empty(), "Unexpected extra HTTP request.");
  auto reply = std::move(pending.front());
  pending.pop_front();
  Check(url.find(reply.addressPart) != url.npos, "Unexpected provider URL.");
  Check(reply.body.size() <= limit && timeoutSeconds > 0, "Invalid transport bound.");
  return reply.body;
}

int main() {
  try {
    Commons();
    Archive();
    Serve({});
    std::cout << "PASS both subtitle providers: explicit tracks, validated cues, rights and integrity\n";
  } catch (const std::exception &e) {
    std::cerr << "FAIL " << e.what() << '\n';
    return 1;
  }
}
