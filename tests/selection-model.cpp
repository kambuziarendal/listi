// SPDX-License-Identifier: MIT
#include "PaneModel.h"
#include "QuickNameFilter.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
static void check(bool ok, const char* label) {
  if (!ok) throw std::runtime_error(label);
  printf("PASS %s\n", label);
}
int main() {
  PaneModel scan;
  for (const auto *name : {"match-b", "other", "match-a"}) {
    auto row = std::make_unique<PaneEntry>();
    row->path = row->name = name;
    scan.AddScanned(std::move(row), "match", true);
  }
  check(scan.Visible().size() == 2 && scan.Visible()[0]->name == "match-b" &&
        scan.HiddenCount() == 1, "incoming rows filter without sorting the previous batch");
  scan.Sort(scan.Sorting());
  check(scan.Selected() == std::vector<std::string>{"match-a", "match-b"},
        "scan completion sorts visible rows and keeps restored selections");
  PaneModel unicode;
  for (const auto *name : {"BLÅBÆR.ØL", "å.pdf", "å*.pdf", "blue.txt"}) {
    auto row = std::make_unique<PaneEntry>();
    row->path = row->name = name;
    unicode.Add(std::move(row));
  }
  unicode.Filter("blåbær.øl");
  check(unicode.Visible().size() == 1 && unicode.Visible().front()->name == "BLÅBÆR.ØL",
        "literal Unicode filter matches the panel row independent of case");
  unicode.Filter("*");
  check(unicode.Visible().size() == 1 && unicode.Visible().front()->name == "å*.pdf",
        "literal pane filter does not interpret shell wildcards");
  unicode.Filter("");
  check(unicode.MatchPattern("BLÅBÆR.ØL", true) == 1 &&
            unicode.MatchPattern("blåbær.øl", true) == 0 &&
            unicode.Selected() == std::vector<std::string>{"BLÅBÆR.ØL"},
        "exact Unicode pattern is case-sensitive and zero matches preserve selection");
  check(unicode.MatchPattern("?.pdf", true) == 1 &&
            unicode.Selected() == std::vector<std::string>{"å.pdf"} &&
            unicode.MatchPattern("[ä-æ].pdf", false) == 1 &&
            unicode.MatchPattern("[!å].pdf", false) == 0 &&
            unicode.MatchPattern("å\\*.pdf", false) == 1 &&
            unicode.MatchPattern("*.pdf", false) == 2,
        "Unicode patterns support single characters, sets, ranges, escaping and stars");
  PaneModel quick;
  const auto row = [](const std::string &name, bool parent = false) {
    auto result = std::make_unique<PaneEntry>();
    result->name = result->path = name;
    result->parent = parent;
    return result;
  };
  quick.Add(row("..", true));
  for (auto name : {"notes.txt", "literal*.txt", "NOTES.TXT", "notes.txt.bak", "å.pdf"})
    quick.Add(row(name));
  quick.Filter("*.txt");
  check(quick.Visible().size() == 2 && quick.Visible().front()->parent &&
            quick.Visible().back()->name == "literal*.txt",
        "legacy quick filter treats *.txt literally and retains the parent row");
  quick.Filter("");
  quick.SetSelection({"NOTES.TXT", "notes.txt", "notes.txt.bak"}, "NOTES.TXT");
  const Listi::QuickNameFilter textFiles("*.txt", true);
  quick.Filter(textFiles);
  check(quick.Visible().size() == 3 && quick.Visible().front()->parent &&
            quick.Selected() == std::vector<std::string>{"notes.txt"} &&
            quick.Focused() && quick.Focused()->name == "notes.txt" &&
            !quick.IsSelected("NOTES.TXT"),
        "opt-in glob matches whole case-sensitive names and removes hidden selection and focus");
  quick.AddScanned(row("arrived.txt"), textFiles, true);
  quick.AddScanned(row("arrived.txt.bak"), textFiles, true);
  check(quick.Selected() == std::vector<std::string>{"notes.txt", "arrived.txt"} &&
            !quick.IsSelected("arrived.txt.bak") && quick.HiddenCount() == 4 &&
            !textFiles.Matches("ghost.txt.bak") && textFiles.Matches("ghost.txt"),
        "arriving rows and comparison names share the compiled glob");
  quick.Filter(Listi::QuickNameFilter("?.pdf", true));
  check(quick.Visible().size() == 2 && quick.Visible().back()->name == "å.pdf" &&
            quick.Selected().empty(),
        "glob question mark matches a single Unicode character");
  quick.Filter(Listi::QuickNameFilter("", true));
  check(quick.Visible().size() == 8 && quick.Selected().empty(),
        "clearing glob restores all rows without restoring hidden selections");
  quick.Filter("*.txt");
  check(quick.Visible().size() == 2 && quick.Visible().back()->name == "literal*.txt",
        "returning to literal mode keeps the same filter text literal");
  PaneModel transfer;
  transfer.Add(row("/fixture", true));
  const auto addLocal = [&](const char *name, int node, const char *path = nullptr) {
    auto entry = row(name);
    entry->path = path ? path : std::string("/fixture/") + name;
    entry->device = 7;
    entry->node = node;
    transfer.Add(std::move(entry));
  };
  addLocal("one.txt", 10);
  addLocal("literal*.txt", 11);
  addLocal("ONE.TXT", 12);
  addLocal("other.txt.bak", 13);
  addLocal("unverified.txt", -1);
  addLocal("remote.txt", 14, "sftp://test/remote.txt");
  addLocal("duplicate.txt", 15);
  addLocal("hidden alternate", 16, "/fixture/duplicate.txt");
  const Listi::QuickNameFilter literalTextFiles("*.txt");
  transfer.Filter(literalTextFiles);
  check(transfer.SelectFilteredLocal(literalTextFiles), "use literal filter without converting it to a glob");
  transfer.Filter("");
  const auto literalNodes = transfer.SelectedLocalIdentities();
  check(transfer.Selected() == std::vector<std::string>{"/fixture/literal*.txt"} &&
            literalNodes.at("/fixture/literal*.txt").inode == 11,
        "clearing a converted literal filter reveals rows without expanding the selection");
  transfer.Filter(textFiles);
  check(transfer.SelectFilteredLocal(textFiles), "use visible glob matches as a local selection");
  transfer.Filter("");
  const auto globNodes = transfer.SelectedLocalIdentities();
  check(transfer.Visible().size() == 9 && transfer.Visible().front()->parent &&
            transfer.Selected() == std::vector<std::string>{"/fixture/literal*.txt", "/fixture/one.txt"} &&
            globNodes.at("/fixture/literal*.txt").device == 7 &&
            globNodes.at("/fixture/literal*.txt").inode == 11 &&
            globNodes.at("/fixture/one.txt").inode == 10 &&
            transfer.Focused()->path == "/fixture/literal*.txt",
        "conversion preserves verified identities and focused match without selecting hidden duplicates");
  check(!transfer.SelectFilteredLocal(Listi::QuickNameFilter("")) &&
            !transfer.SelectFilteredLocal(Listi::QuickNameFilter("absent*", true)) &&
            transfer.SelectedLocalIdentities().size() == globNodes.size(),
        "empty criterion and no matches do not change the selected identities");
  transfer.searchRowsStale = true;
  check(!transfer.SelectFilteredLocal(textFiles) && transfer.SelectedLocalIdentities().empty(),
        "stale rows cannot be converted into local operation inputs");
  PaneModel regex;
  regex.Add(row("..", true));
  const auto image = [&](const char *name, int node) {
    auto entry = row(name);
    entry->path = std::string("/fixture/") + name;
    entry->device = 8;
    entry->node = node;
    return entry;
  };
  regex.Add(image("cover.jpg", 20));
  regex.Add(image("thumbnail.png", 21));
  regex.Add(image("COVER.JPG", 22));
  regex.Add(image("image.png.bak", 23));
  regex.Add(image("notes.txt", 24));
  using Listi::NameFilterMode;
  Listi::QuickNameFilterState draft;
  check(draft.Update(R"(\.(jpg|png)$)", NameFilterMode::Regex), "POSIX regex compiles");
  regex.Filter(draft.Applied());
  check(regex.Visible().size() == 3 && regex.Visible().front()->parent &&
            regex.SelectFilteredLocal(draft.Applied()),
        "case-sensitive regex filters filenames and converts its visible matches");
  const auto selectedImages = regex.SelectedLocalIdentities();
  check(selectedImages.size() == 2 && selectedImages.at("/fixture/cover.jpg").inode == 20 &&
            selectedImages.at("/fixture/thumbnail.png").inode == 21,
        "regex selection retains the matching stored identities");
  const auto *applied = &draft.Applied();
  check(draft.Update(R"(\.(jpg|png)$)", NameFilterMode::Regex) && &draft.Applied() == applied,
        "unchanged regex reuses its compiled criterion");
  check(!draft.Update(R"(\.(jpg|)", NameFilterMode::Regex) && !draft.Error().empty() &&
            &draft.Applied() == applied, "unfinished regex leaves the last compiled criterion in place");
  const Listi::QuickNameFilter invalid("[", NameFilterMode::Regex);
  regex.Filter(invalid);
  check(!invalid.Matches("cover.jpg") && !regex.SelectFilteredLocal(invalid) &&
            regex.Visible().size() == 3 && regex.SelectedLocalIdentities().size() == 2,
        "invalid regex is not match-all and changes neither rows nor marks");
  regex.AddScanned(image("arriving.jpg", 25), draft.Applied(), false);
  regex.AddScanned(image("new.txt", 26), draft.Applied(), false);
  check(regex.Visible().size() == 4 && regex.SelectedLocalIdentities().size() == 2,
        "scan batches during an invalid edit share the last valid regex");
  check(draft.Update(R"(\.png$)", NameFilterMode::Regex) && draft.Error().empty(),
        "correcting the regex clears the error");
  regex.Filter(draft.Applied());
  check(regex.Visible().size() == 2 && regex.SelectFilteredLocal(draft.Applied()) &&
            regex.SelectedLocalIdentities().at("/fixture/thumbnail.png").inode == 21,
        "corrected regex applies normally and converts only its visible match");
  check(draft.Update("", NameFilterMode::Regex) && !draft.Applied().Active(),
        "clearing regex text is a valid unfiltered state");
  regex.Filter(draft.Applied());
  check(regex.Visible().size() == 8 &&
            regex.Selected() == std::vector<std::string>{"/fixture/thumbnail.png"},
        "clearing after regex conversion reveals the folder and preserves only confirmed marks");
  check(draft.Update(std::string(128, 'x'), NameFilterMode::Regex) &&
            !draft.Update(std::string(129, 'x'), NameFilterMode::Regex) &&
            !draft.Update("x{10}", NameFilterMode::Regex) &&
            !draft.Update(R"((x)\1)", NameFilterMode::Regex),
        "length, counted repeats and backreferences are rejected before compilation");
  check(draft.Update(R"(x\{10\})", NameFilterMode::Regex) && draft.Applied().Matches("x{10}"),
        "escaped braces in regex match literal text");
  PaneModel model;
  std::vector<std::string> paths;
  for (int i = 0; i < 10000; ++i) {
    auto e = std::make_unique<PaneEntry>();
    char name[24]; snprintf(name, sizeof(name), "item-%05d", i);
    e->name = name; e->path = std::string("/fixture/") + name;
    e->device = 1;
    e->node = i + 1;
    paths.push_back(e->path); model.Add(std::move(e));
  }
  auto parent = std::make_unique<PaneEntry>();
  parent->name = ".."; parent->path = "/fixture"; parent->parent = true;
  model.Add(std::move(parent)); model.Filter("");
  auto start = std::chrono::steady_clock::now();
  for (int i = 0; i < 20; ++i) model.SetSelection(paths, paths.back());
  auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
  printf("20 full selections of 10000 entries: %lld us\n", (long long)us);
  check(model.Selected() == paths, "large selection preserves visible order");
  bool tooMany = false;
  try {
    model.SelectedLocalIdentities(1024);
  } catch (const std::runtime_error &) {
    tooMany = true;
  }
  check(tooMany, "a bounded action refuses an oversized selection before building its node map");
  check(!model.OnlySelected(), "multiple rows are not a single inspection target");
  check(model.Focused()->path == paths.back(), "focus preserved");
  model.SetSelection({paths[0], paths[0], "/fixture", "/missing"}, paths[0]);
  check(model.Selected() == std::vector<std::string>{paths[0]}, "duplicate, parent and absent entries excluded");
  check(model.OnlySelected() && model.OnlySelected()->path == paths[0], "one visible target");
  const auto nodes = model.SelectedLocalIdentities();
  check(nodes.size() == 1 && nodes.at(paths[0]).device == 1 &&
            nodes.at(paths[0]).inode == 1,
        "file operations inherit the original identity from the selected visible row");
  model.RestoreSelection({paths[1], paths[1]});
  check(model.Selected().size() == 2, "restore extends existing selection");
  check(model.MatchPattern("*", false) == paths.size(), "wildcard excludes the parent row");
  const auto beforePreview = model.Selected();
  check(model.MatchPattern("item-0000?", false) == 10 &&
            model.MatchPattern("ITEM-*", false) == 0 &&
            model.MatchPattern("fixture/*", false) == 0,
        "wildcard uses case-sensitive whole names, not paths");
  check(model.Selected() == beforePreview, "preview leaves selection untouched");
  check(model.MatchPattern("item-0000?", true) == 10 &&
            model.Selected() == std::vector<std::string>(paths.begin(), paths.begin() + 10) &&
            model.Focused()->path == paths.front(),
        "confirmed pattern replaces selection and focuses the first match");
  const auto matched = model.Selected();
  check(model.MatchPattern("absent*", true) == 0 && model.Selected() == matched,
        "zero matches preserve the current selection");
  model.Filter("item-00000");
  check(model.MatchPattern("*", true) == 1 &&
            model.Selected() == std::vector<std::string>{paths[0]},
        "pattern selection respects the current literal filter");
  model.SetSelection(paths, paths[0]);
  check(model.Selected() == std::vector<std::string>{paths[0]}, "hidden entries excluded");
  auto duplicate = std::make_unique<PaneEntry>();
  duplicate->name = "item-00000";
  duplicate->path = paths[0];
  duplicate->device = 1;
  duplicate->node = 1;
  model.Add(std::move(duplicate));
  model.Filter("item-00000");
  check(model.Selected().size() == 2 && !model.OnlySelected(), "same-path rows are ambiguous");
  bool ambiguous = false;
  try {
    model.SelectedLocalIdentities();
  } catch (const std::runtime_error &) {
    ambiguous = true;
  }
  check(ambiguous, "ambiguous local selection cannot authorize a file operation");
  model.SetSelection({}, "");
  check(model.Selected().empty() && model.Focused() == nullptr, "empty selection clears focus");

  PaneModel remote;
  auto member = std::make_unique<PaneEntry>();
  member->name = "child";
  member->path = "sftp://example.invalid/child";
  member->kind = 2;
  member->modified = 128;
  member->modifiedKnown = true;
  member->modifiedFraction = "123";
  member->sizeKnown = false;
  member->providerIdentity = "node-5";
  remote.Add(std::move(member));
  remote.Filter("");
  remote.Select(1);
  check(remote.Selected().size() == 1 && remote.SelectedLocalIdentities().empty(),
        "virtual selections need no local node identity");
  const auto selected = remote.SelectedRemoteEntries().at("sftp://example.invalid/child");
  check(selected.link && !selected.directory && !selected.sizeKnown && selected.modifiedKnown &&
            selected.modified == 128 && selected.modifiedFraction == "123" &&
            selected.providerIdentity == "node-5",
        "remote deletion binds the type and available revision from the displayed row");
}
