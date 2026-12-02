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

  const Reply generic{"list=allpages", R"({"query":{"allpages":[
    {"ns":102,"title":"TimedText:Film One.webm.no.srt"}]}})"};
  const std::string local = "https://commons.wikimedia.org/w/api.php?action=timedtext&title=File%3AFilm_One.webm";
  const auto metadata = [](const std::string& lang, const std::string& src) -> Reply {
    return {"prop=videoinfo&viprop=timedtext&titles=File%3AFilm%20One.webm",
      R"({"query":{"pages":[{"ns":6,"title":"File:Film One.webm","imagerepository":"local",)"
      R"("videoinfo":[{"timedtext":[{"kind":"subtitles","type":"text/vtt","srclang":")" + lang +
      R"(","src":")" + src + R"("}]}]}]}})"};
  };
  const auto correct = metadata("nb", local + "&lang=no&trackformat=vtt&origin=%2A");
  Serve({generic, correct});
  Check(FindCommonsTitles("Film", "nb") == Names{"Film One.webm"}, "Find a provider-confirmed Bokmål alias.");
  const Reply noNb{"titles=TimedText%3AFilm%20One.webm.nb.srt", R"({"query":{"pages":[
    {"ns":102,"title":"TimedText:Film One.webm.nb.srt","missing":true}]}})"};
  const Reply noSource{"titles=TimedText%3AFilm%20One.webm.no.srt", R"({"query":{"pages":[
    {"ns":102,"title":"TimedText:Film One.webm.no.srt"}]}})"};
  const auto bokmal = [] { return FetchCommonsVtt("Film One.webm", "nb"); };
  Serve({noNb, correct, noSource, {"trackformat=vtt&title=File%3AFilm%20One.webm&lang=no", vtt}});
  actual = bokmal();
  ValidateSubtitleVtt(actual);
  Check(actual.find(vtt.substr(8)) != actual.npos && actual.find("TimedText%3AFilm%20One.webm.no.srt") != actual.npos,
        "Credit the actual no page when fetching the confirmed nb track.");
  Serve({noNb, correct, {"prop=info", R"({"query":{"pages":[
    {"ns":102,"title":"TimedText:Film One.webm.no.srt","missing":true}]}})"}});
  Refuses(bokmal);
  Serve({{"prop=info", R"({"query":{"pages":[{"ns":102,"title":"TimedText:Film One.webm.nb.vtt"}]}})"},
         {"trackformat=vtt&title=File%3AFilm%20One.webm&lang=nb", vtt}});
  Check(bokmal().find("TimedText%3AFilm%20One.webm.nb.vtt") != std::string::npos,
        "An exact nb page must not be replaced by a generic no track.");
  for (const auto& mismatch : {metadata("nn", local + "&lang=no&trackformat=vtt"),
       metadata("nb", local + "&lang=nn&trackformat=vtt"),
       metadata("nb", "https://example.invalid/" + local + "&lang=no&trackformat=vtt"),
       metadata("nb", local + "Other&lang=no&trackformat=vtt"),
       Reply{"prop=videoinfo", R"({"query":{"pages":[{"ns":6,"title":"File:Film One.webm"}]}})"}}) {
    Serve({generic, mismatch});
    Check(FindCommonsTitles("Film", "nb").empty(), "Do not suggest an unconfirmed alias.");
    Serve({noNb, mismatch});
    Refuses(bokmal);
  }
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
  // The query must remain literal within the quoted IA field. Restricted
  // rows and duplicates cannot be turned into selectable item identities.
  Serve({{"title%3A%22Film%20%5C%22One%5C%22%22", R"({"response":{"docs":[
    {"title":"Film One","identifier":"fixture","access-restricted-item":"false"},
    {"title":"Film One","identifier":"fixture"},
    {"title":"Locked","identifier":"other","access-restricted-item":"true"},
    {"title":"Invalid ID","identifier":"../bad"}]}})"}});
  const auto hits = SearchArchiveItems("Film \"One\"", "es");
  Check(hits.size() == 1 && hits.front().id == "fixture" && hits.front().title == "Film One",
        "Search must return distinct public IA item IDs with their titles.");
  Serve({{"advancedsearch.php?", R"({"response":{"docs":"unavailable"}})"}});
  Refuses([] { SearchArchiveItems("Film", "es"); });
  Serve({});
  Refuses([] { SearchArchiveItems("/private/video.mov", "es"); });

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
  auto withoutCredits = Inventory();
  const auto fields = withoutCredits.find(",\"creator\":");
  withoutCredits.erase(fields, withoutCredits.find('}', fields) - fields);
  Serve({{metadataUrl, withoutCredits}, {trackUrl, srt}});
  actual = fetch();
  Check(actual.find("No rights information supplied") != actual.npos &&
        actual.find("Credited creator:") == actual.npos && actual.find("creativecommons") == actual.npos,
        "A public track without rights metadata is usable but must not gain invented attribution.");
  auto rightsOnly = withoutCredits;
  rightsOnly.insert(rightsOnly.find("\"identifier\""), R"("rights":"See the collection's terms.",)");
  Serve({{metadataUrl, rightsOnly}, {trackUrl, srt}});
  actual = fetch();
  Check(actual.find("See the collection's terms.") != actual.npos &&
        actual.find("Item rights link:") == actual.npos, "Use stated rights without inferring a license URL.");
  const std::string pdm = "https://creativecommons.org/publicdomain/mark/1.0/";
  auto publicDomain = Inventory(pdm);
  publicDomain.insert(publicDomain.find("\"identifier\""), R"("rights":"Public domain statement.",)");
  Serve({{metadataUrl, publicDomain}, {trackUrl, srt}});
  actual = fetch();
  Check(actual.find(pdm) != actual.npos && actual.find("Public domain statement.") != actual.npos,
        "Preserve the item's Public Domain Mark and its own rights statement.");

  auto withTrackRights = publicDomain;
  withTrackRights.insert(withTrackRights.find("\"name\":\"Film_es.srt\""),
      R"("creator":"Caption author","licenseurl":"https://creativecommons.org/licenses/by/4.0/","rights":"Translation credit required.",)");
  Serve({{metadataUrl, withTrackRights}, {trackUrl, srt}});
  actual = fetch();
  Check(actual.find(pdm) != actual.npos && actual.find("Subtitle creator: Caption author") != actual.npos &&
        actual.find("Subtitle rights link: https://creativecommons.org/licenses/by/4.0/") != actual.npos &&
        actual.find("Subtitle rights: Translation credit required.") != actual.npos,
        "Do not silently apply the video's public-domain mark to a separately credited subtitle.");

  for (const auto key : {"access-restricted-item", "private", "blocked"}) {
    auto restricted = publicDomain;
    restricted.insert(restricted.find("\"identifier\""), std::string("\"") + key + "\":true,");
    Serve({{metadataUrl, restricted}});
    Refuses(fetch);
  }
  auto dark = publicDomain;
  dark.insert(1, R"("is_dark":"true",)");
  Serve({{metadataUrl, dark}});
  Refuses(fetch);

  auto privateTrack = Inventory();
  privateTrack.insert(privateTrack.find("\"name\":\"Film_es.srt\""), R"("private":"true",)");
  Serve({{metadataUrl, privateTrack}});
  Check(FindArchiveSubtitles("fixture", "es") == Names{"Other.es.vtt"},
        "Only the public sibling may be selected.");
  Serve({{metadataUrl, privateTrack}});
  Refuses(fetch); // Even if this track was public at search time, do not request its bytes.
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
