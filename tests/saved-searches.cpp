// SPDX-License-Identifier: MIT
#include "SavedSearches.h"
#include "MessageStore.h"
#include <Application.h>
#include <fstream>
#include <iostream>
#include <unistd.h>
using namespace Listi;
int main() {
  BApplication app("application/x-vnd.Kambuzi-Listi-SavedSearchTest");
  int checks = 0, failures = 0;
  auto check = [&](bool ok, const char *label) { ++checks; failures += !ok; std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl; };
  auto rejects = [&](auto fn, const char *label) { bool caught = false; try { fn(); } catch (const std::exception &) { caught = true; } check(caught, label); };
  SavedSearches saved;
  SavedSearch item{"  Tekst Å  ", {"/boot/home/offline-synthetic", "name==\"*.txt\"", true, false}, true};
  saved.Put(item, false);
  check(saved.Find("Tekst Å") && saved.Items().size() == 1, "trimmed Unicode search name, offline root accepted without executing query");
  auto restored = SavedSearches::FromMessage(saved.Message());
  const auto *copy = restored.Find("Tekst Å");
  check(copy && copy->live && copy->request.predicate && !copy->request.includeTrash && copy->request.expression == item.request.expression, "all criteria roundtrip, no results stored");
  rejects([&] { saved.Put(item, false); }, "duplicate name rejected");
  item.request.expression = "name==\"*.cpp\""; item.request.includeTrash = true; saved.Put(item, true);
  check(saved.Find("Tekst Å")->request.includeTrash && saved.Find("Tekst Å")->request.expression == item.request.expression, "explicit update replaces criteria");
  auto invalid = item; invalid.name = "missing";
  rejects([&] { saved.Put(invalid, true); }, "missing update refused");
  invalid.name = "bad\nname"; rejects([&] { saved.Put(invalid, false); }, "control character name refused");
  invalid.name = std::string(81, 'x'); rejects([&] { saved.Put(invalid, false); }, "oversized name refused");
  invalid.name = ""; rejects([&] { saved.Put(invalid, false); }, "empty name refused");
  invalid = item; invalid.name = "bad"; invalid.request.root = "smb://host/share";
  rejects([&] { saved.Put(invalid, false); }, "unsupported provider refused");
  invalid.request.root = "/boot/home"; invalid.request.expression = "";
  rejects([&] { saved.Put(invalid, false); }, "empty expression refused");
  invalid.request.expression = std::string(4097, 'x'); rejects([&] { saved.Put(invalid, false); }, "oversized expression refused");
  invalid.request.expression = std::string("a\0b", 3); rejects([&] { saved.Put(invalid, false); }, "embedded NUL refused");
  invalid = item; invalid.name = "bad"; invalid.request.predicate = false;
  rejects([&] { saved.Put(invalid, false); }, "live literal mode refused");
  invalid.live = false; saved.Put(invalid, false);
  check(saved.Find("bad") && !saved.Find("bad")->request.predicate, "literal snapshot criteria supported");
  saved.Remove("bad"); check(!saved.Find("bad") && saved.Items().size() == 1, "forget removes definition only");
  SavedSearches literals;
  SavedSearch textSearch{"Text", {"/boot/home", "a.[b]*"}, false};
  literals.Put(textSearch, false);
  const auto oldCriteria = SavedSearches::FromMessage(literals.Message());
  check(!oldCriteria.Find("Text")->request.content, "legacy literal criteria still search names");
  check(oldCriteria.Find("Text")->IsCollectionNameRule(),
        "saved literal filename criteria also work as collection rules");
  auto filtered = textSearch;
  filtered.request.filters.extension = "pdf";
  check(!filtered.IsCollectionNameRule() && !saved.Find("Tekst Å")->IsCollectionNameRule(),
        "filtered and indexed searches cannot accidentally become name-only rules");
  SavedSearch sizeSearch{"Size range", {"/boot/home", ""}, false};
  sizeSearch.request.filters.minimumSize = "1 KiB";
  sizeSearch.request.filters.maximumSize = "2048 B";
  literals.Put(sizeSearch, false);
  const auto sizeRules = SavedSearches::FromMessage(literals.Message());
  const auto *range = sizeRules.Find("Size range");
  check(range && range->IsCollectionSizeRule() && !range->IsCollectionNameRule(),
        "typed size-only rule survives storage without becoming a text rule");
  sizeSearch.request.filters.throughDate = "2026-12-01";
  check(!sizeSearch.IsCollectionSizeRule(), "additional date criterion is never silently dropped");
  textSearch.request.content = true;
  check(!textSearch.IsCollectionNameRule(), "content search is not a name rule");
  literals.Put(textSearch, true);
  const auto textCriteria = SavedSearches::FromMessage(literals.Message());
  check(textCriteria.Find("Text")->request.content &&
        textCriteria.Find("Text")->request.expression == "a.[b]*",
        "literal contents mode roundtrips in saved criteria");
  textSearch.request.predicate = true;
  rejects([&] { literals.Put(textSearch, true); }, "BFS formula cannot also search literal contents");
  textSearch.request.predicate = false;
  textSearch.request.secondRoot = "/boot/home/second";
  literals.Put(textSearch, true);
  const auto pairedMessage = literals.Message();
  const auto paired = SavedSearches::FromMessage(pairedMessage);
  check(pairedMessage.GetInt32("version", 0) == 3 &&
        paired.Find("Text")->request.secondRoot == textSearch.request.secondRoot &&
        paired.Find("Text")->request.content,
        "named two-folder search preserves scope and mode without downgrading the format");
  textSearch.live = true;
  rejects([&] { literals.Put(textSearch, true); }, "two-folder searches cannot be live");
  textSearch.live = false;
  textSearch.request.content = false;
  textSearch.request.predicate = true;
  rejects([&] { literals.Put(textSearch, true); }, "two-folder searches cannot be indexed");
  rejects([&] { saved.Remove("missing"); }, "missing forget refused");
  BMessage wrong = saved.Message(); wrong.ReplaceInt32("version", 4);
  rejects([&] { SavedSearches::FromMessage(wrong); }, "unknown format preserved by refusal");
  BMessage malformed; malformed.AddInt32("version", 1); malformed.AddString("search", "wrong");
  rejects([&] { SavedSearches::FromMessage(malformed); }, "wrong list type refused");
  BMessage entry; entry.AddString("name", "broken"); malformed.RemoveName("search"); malformed.AddMessage("search", &entry);
  rejects([&] { SavedSearches::FromMessage(malformed); }, "missing typed criteria refused");
  SavedSearches full;
  for (size_t i = 0; i < SavedSearches::Limit; ++i) { item.name = "Search " + std::to_string(i); full.Put(item, false); }
  check(SavedSearches::FromMessage(full.Message()).Items().size() == 64, "64-search boundary roundtrips");
  item.name = "overflow"; rejects([&] { full.Put(item, false); }, "65th definition refused");
  std::string file = "/boot/home/listi-saved-search-test-" + std::to_string(getpid());
  check(SavedSearches::Load(file).Items().empty(), "missing store starts empty");
  saved.Save(file); check(SavedSearches::Load(file).Find("Tekst Å"), "native atomic disk roundtrip");
  auto read = [&] { std::ifstream f(file); return std::string(std::istreambuf_iterator<char>(f), {}); };
  auto before = read(); rejects([&] { saved.Save(file + "/missing"); }, "write error reported");
  check(read() == before, "write failure preserves previous bytes");
  SaveMessageStore(file, wrong); before = read(); rejects([&] { SavedSearches::Load(file); }, "unknown on-disk format refused");
  check(before == read(), "unknown on-disk format unchanged");
  std::ofstream(file, std::ios::trunc) << "corrupt"; rejects([&] { SavedSearches::Load(file); }, "corrupt store refused");
  check(read() == "corrupt", "corrupt store untouched");
  BMessage empty; SaveMessageStore(file, empty); rejects([&] { SavedSearches::Load(file); }, "empty serialized message is not a missing file");
  std::ofstream(file, std::ios::trunc); rejects([&] { SavedSearches::Load(file); }, "zero-byte store refused");
  unlink(file.c_str()); std::cout << checks << " checks, " << failures << " failures\n"; return failures ? 1 : 0;
}
