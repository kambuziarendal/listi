// SPDX-License-Identifier: MIT
#include "ShelfCollections.h"
#include "PortableShelf.h"
#include "MessageStore.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace Listi;
namespace fs = std::filesystem;
namespace {
struct Fixture {
  fs::path root;
  Fixture() {
    char path[] = "/boot/home/Listi-collections-XXXXXX";
    const char *created = mkdtemp(path);
    if (!created)
      throw std::runtime_error("Could not create collection fixture.");
    root = fs::canonical(created);
  }
  ~Fixture() {
    std::error_code error;
    fs::remove_all(root, error);
  }
};

void Check(bool success, const char *name) {
  if (!success)
    throw std::runtime_error(name);
  std::cout << "PASS " << name << '\n';
}

template <typename Test>
bool Refused(Test test) {
  try {
    test();
    return false;
  } catch (const std::runtime_error &) {
    return true;
  }
}

void Load(Shelf &shelf, const std::string &records, const std::string &name) {
  auto collections = ShelfCollections::Load(records);
  auto item = collections.Find(name);
  if (!item)
    throw std::runtime_error("Missing test collection.");
  shelf.Load(item->entries, shelf.Snapshot().revision);
}

std::string Read(const fs::path &file) {
  std::ifstream stream(file);
  return {std::istreambuf_iterator<char>(stream), {}};
}
}

static void CheckExchangedNames(const fs::path &folder) {
  fs::create_directory(folder);
  const auto a = folder / "a";
  const auto b = folder / "b";
  const auto tmp = folder / "temp";
  std::ofstream(a) << "first";
  std::ofstream(b) << "second";
  Shelf shelf;
  shelf.Add({a.string(), b.string()});
  ShelfCollections collections;
  collections.Put("Pair", shelf.Snapshot(), false);
  const auto records = (folder / "records").string();
  collections.Save(records);

  const std::set<std::string> both{a.string(), b.string()};
  ShelfCollections::SaveSelection(records, *collections.Find("Pair"), both);
  const auto remembered = ShelfCollections::Load(records);
  Check(remembered.Find("Pair")->selectedPaths == both &&
        Refused([&] { ShelfCollections::SaveSelection(records, *collections.Find("Pair"), {}); }),
        "remember multiple references and reject a stale selection edit");
  ShelfCollections::SaveSelection(records, *remembered.Find("Pair"), {});
  Check(ShelfCollections::Load(records).Find("Pair")->selectedPaths.empty(),
        "explicit empty selection clears the saved subset");

  fs::rename(a, tmp);
  fs::rename(b, a);
  fs::rename(tmp, b);
  Load(shelf, records, "Pair");
  const auto swapped = shelf.Snapshot();
  Check(swapped.entries[0].path == b.string() &&
            swapped.entries[1].path == a.string() &&
            swapped.entries[0].State() == ShelfState::Ready &&
            swapped.entries[1].State() == ShelfState::Ready,
        "reloading exchanged names follows both originals");
  const auto batch = swapped.SelectedDocuments(both);
  Check(batch.size() == 2 && batch[0].path == b.string() && batch[1].path == a.string(),
        "application batch follows restored collection order rather than path order");
  const auto subset = swapped.SelectedDocuments({b.string()});
  Check(subset.size() == 1 && subset.front().path == b.string(),
        "application batch excludes unselected collection members");
  auto ambiguous = swapped;
  ++ambiguous.revision;
  ambiguous.entries[1].proof = ambiguous.entries[0].proof;
  Check(ambiguous.RetainSelection(swapped, {b.string()}).empty(),
        "do not keep a selection when two references claim its identity");

  fs::remove(a);
  Check(Refused([&] { swapped.SelectedDocuments(both); }) &&
            swapped.SelectedDocuments({b.string()}).size() == 1,
        "a stale selected reference blocks the whole batch, not an unrelated subset");
  Load(shelf, records, "Pair");
  const auto blocked = shelf.Snapshot();
  Check(blocked.entries[0].path == a.string() &&
            blocked.entries[1].path == b.string() &&
            blocked.entries[0].State() != ShelfState::Ready &&
            blocked.entries[1].State() != ShelfState::Ready &&
            Refused([&] { CheckShelfSources(blocked, Action::Move); }),
        "an unavailable reference retains its path; no duplicate or wrong move");
}

static void CheckPortable(const fs::path &root) {
  auto project = root / "Project";
  const auto moved = root / "Moved";
  fs::create_directories(project / "East");
  fs::create_directories(project / "West");
  std::ofstream(project / "East/Note.txt") << "east";
  std::ofstream(project / "West/Note.txt") << "west";
  Shelf original, imported;
  original.Add({(project / "West/Note.txt").string(), (project / "East/Note.txt").string()});
  const auto saved = original.Snapshot();
  const auto file = project / "Collection.listishelf";
  ExportPortableShelf(file.string(), saved);
  const auto bytes = Read(file);
  Check(bytes.find(project.string()) == std::string::npos &&
            bytes.find("West/Note.txt") != std::string::npos &&
            Refused([&] { ExportPortableShelf(file.string(), saved); }) && Read(file) == bytes,
        "portable file stores relative paths and will not overwrite an existing file");
  fs::rename(project, moved);
  const auto relocated = moved / file.filename();
  ImportPortableShelf(relocated.string(), imported, 0);
  const auto result = imported.Snapshot();
  Check(result.entries.size() == 2 &&
        result.entries[0].path == (moved / "West/Note.txt").string() &&
        result.entries[1].path == (moved / "East/Note.txt").string() &&
        result.entries[0].identity.inode == saved.entries[0].identity.inode &&
        result.entries[1].identity.inode == saved.entries[1].identity.inode &&
        result.entries[0].State() == ShelfState::Ready &&
        result.entries[1].State() == ShelfState::Ready,
        "portable import verifies both moved identities in saved order");
  auto invalid = LoadMessageStore(relocated.string());
  BMessage row;
  Check(invalid.FindMessage("entry", 0, &row) == B_OK &&
        row.ReplaceString("path", "../outside") == B_OK &&
        invalid.ReplaceMessage("entry", 0, &row) == B_OK, "prepare traversal fixture");
  const auto malformed = (moved / "malformed").string();
  SaveMessageStore(malformed, invalid);
  Check(Refused([&] { ImportPortableShelf(malformed, imported, result.revision); }),
        "portable path cannot traverse above the collection root");
  fs::rename(moved / "West", root / "outside");
  fs::create_directory_symlink(root / "outside", moved / "West");
  Check(Refused([&] { ImportPortableShelf(relocated, imported, result.revision); }),
        "intermediate symlink cannot redirect an otherwise matching original outside the root");
  fs::remove(moved / "West");
  Check(Refused([&] { ImportPortableShelf(relocated, imported, result.revision); }),
        "missing portable reference is not searched for elsewhere");
  fs::create_directory(moved / "West");
  std::ofstream(moved / "West/Note.txt") << "replacement";
  Check(Refused([&] { ImportPortableShelf(relocated, imported, result.revision); }) &&
        imported.Snapshot().revision == result.revision && Read(relocated) == bytes,
        "wrong same-named file is rejected without partial import or document changes");
}

int main(int argc, char **argv) {
  try {
    // Optional two-process probe for restart and mount-cycle verification.
    if (argc == 4 && std::string(argv[1]) == "--save-reference") {
      Shelf shelf;
      shelf.Add({argv[3]});
      const auto snapshot = shelf.Snapshot();
      Check(snapshot.entries.front().proof.has_value(), "mounted BFS proof");
      ShelfCollections collections;
      collections.Put("mount probe", snapshot, false);
      collections.Save(argv[2]);
      return 0;
    }
    if (argc == 5 && std::string(argv[1]) == "--check-reference") {
      Shelf shelf;
      Load(shelf, argv[2], "mount probe");
      const auto entry = shelf.Snapshot().entries.front();
      const std::string expected(argv[4]);
      Check(entry.path == argv[3] &&
                ((expected == "ready" && entry.State() == ShelfState::Ready) ||
                 (expected == "missing" && entry.State() == ShelfState::Missing) ||
                 (expected == "ambiguous" &&
                  entry.State() == ShelfState::Ambiguous)),
            "saved mount probe resolves to the expected path and state");
      return 0;
    }
    Fixture fixture;
    CheckPortable(fixture.root);
    CheckExchangedNames(fixture.root / "exchange");
    auto folder = fixture.root / "known";
    const auto movedFolder = fixture.root / "known-renamed";
    const auto other = fixture.root / "unrelated";
    const auto records = (fixture.root / "records").string();
    fs::create_directory(folder);
    fs::create_directory(other);
    const auto original = folder / "original";
    const auto renamed = folder / "renamed";
    const auto moved = other / "moved";
    const auto sameName = other / "original";
    std::ofstream(original) << "original bytes";
    const auto link = fixture.root / "dangling-link";
    fs::create_symlink("not-there", link);

    Shelf shelf;
    shelf.Add({original.string(), link.string()});
    const auto initial = shelf.Snapshot();
    Check(initial.entries[0].proof.has_value(),
          "capture original proof on persistent BFS");
    ShelfCollections collections;
    collections.Put("  Daily  ", initial, false);
    Check(Refused([&] { collections.Put("Daily", initial, false); }),
          "duplicate names require explicit replacement");
    collections.Save(records);
    Shelf reopened;
    Load(reopened, records, "Daily");
    auto restored = reopened.Snapshot();
    Check(restored.entries.size() == 2 &&
              restored.entries[0].State() == ShelfState::Ready &&
              restored.entries[1].State() == ShelfState::Ready &&
              restored.entries[1].path == link.string(),
          "load records into a new Shelf and match symlink without following");

    reopened.Reorder({link.string(), original.string()}, restored.revision);
    const auto reordered = reopened.Snapshot();
    Check(reordered.entries[0].path == link.string() &&
              reordered.entries[0].proof->entry == restored.entries[1].proof->entry &&
              reordered.entries[1].path == original.string() &&
              reordered.entries[1].proof->entry == restored.entries[0].proof->entry,
          "reordering carries both saved identities with their entries");
    Check(Refused([&] { reopened.Reorder({original.string(), link.string()}, restored.revision); }) &&
              Refused([&] { reopened.Reorder({link.string(), link.string()}, reordered.revision); }) &&
              reopened.Snapshot().revision == reordered.revision &&
              reopened.Snapshot().entries[0].path == link.string(),
          "stale or duplicate reorder cannot partially change the Shelf");
    Load(reopened, records, "Daily");
    restored = reopened.Snapshot();
    Check(restored.entries[0].path == original.string(),
          "working order alone does not overwrite the saved collection");

    const auto previousFolder = fixture.root / "previous-parent";
    fs::rename(folder, previousFolder);
    fs::create_directory(folder);
    fs::rename(previousFolder / "original", original);
    const auto oldParent = restored.entries[0].proof->parent;
    reopened.RefreshSavedReferences();
    restored = reopened.Snapshot();
    Check(restored.entries[0].path == original.string() &&
              !(restored.entries[0].proof->parent == oldParent),
          "refresh updates a changed BFS parent even when the path stayed the same");
    fs::rename(original, renamed);
    reopened.RefreshSavedReferences();
    Check(reopened.Snapshot().entries[0].path == renamed.string(),
          "a later rename is found in the refreshed parent");
    fs::rename(renamed, previousFolder / "original");
    fs::remove(folder);
    fs::rename(previousFolder, folder);

    fs::rename(original, sameName);
    std::ofstream(original) << "indexed decoy";
    Load(reopened, records, "Daily");
    restored = reopened.Snapshot();
    Check(restored.entries[0].path == sameName.string() &&
              restored.entries[0].State() == ShelfState::Ready &&
              Read(original) == "indexed decoy",
          "indexed basename lookup follows a same-volume move, not a decoy");
    fs::remove(original);
    fs::rename(sameName, original);
    Load(reopened, records, "Daily");
    restored = reopened.Snapshot();

    fs::rename(original, renamed);
    std::ofstream(original) << "replacement";
    Check(restored.entries[0].State() == ShelfState::Replaced,
          "reusing a live reference path does not bind to the replacement");
    reopened.RefreshSavedReferences();
    restored = reopened.Snapshot();
    Check(restored.entries[0].path == renamed.string() &&
              restored.entries[0].State() == ShelfState::Ready &&
              Read(original) == "replacement",
          "refresh finds the original after a same-parent rename");
    fs::rename(folder, movedFolder);
    Load(reopened, records, "Daily");
    restored = reopened.Snapshot();
    Check(restored.entries[0].path == (movedFolder / "renamed").string() &&
              restored.entries[0].State() == ShelfState::Ready,
          "load follows the original parent after that directory moved");

    fs::rename(movedFolder / "renamed", moved);
    Load(reopened, records, "Daily");
    Check(reopened.Snapshot().entries[0].State() == ShelfState::Missing,
          "an entry outside the known parent is unavailable, not guessed");
    fs::create_directory(folder);
    std::ofstream(original) << "decoy";
    Load(reopened, records, "Daily");
    restored = reopened.Snapshot();
    Check(restored.entries[0].path == original.string() &&
              restored.entries[0].State() != ShelfState::Ready &&
              Refused([&] { CheckShelfSources(restored, Action::Copy); }),
          "move outside the known parent requires relink; decoy is not queued");
    Check(Refused([&] {
            reopened.Relink(original.string(), moved.string(),
                            restored.revision - 1);
          }) &&
              Refused([&] {
                reopened.Relink(original.string(), link.string(),
                                restored.revision);
              }),
          "reject stale relink requests and duplicate paths");
    reopened.Relink(original.string(), moved.string(), restored.revision);
    auto relinked = reopened.Snapshot();
    Check(relinked.entries[0].path == moved.string() &&
              relinked.entries[0].State() == ShelfState::Ready &&
              Read(original) == "decoy" && Read(moved) == "original bytes",
          "explicit relink changes the reference only");

    auto stale = relinked;
    ++stale.entries[0].proof->entry.seconds;
    collections.Put("Stale birth stamp", stale, false);
    auto untrusted = relinked;
    untrusted.entries[0].proof.reset();
    collections.Put("No proof", untrusted, false);
    collections.Put("Daily", relinked, true);
    collections.Save(records);
    Load(reopened, records, "Stale birth stamp");
    Check(reopened.Snapshot().entries[0].State() == ShelfState::Replaced,
          "path, volume and inode alone do not prove a reused node is original");
    Load(reopened, records, "No proof");
    Check(reopened.Snapshot().entries[0].State() == ShelfState::Ambiguous,
          "a filesystem without a supported proof must be explicitly relinked");
    Load(reopened, records, "Daily");
    Check(reopened.Snapshot().entries[0].State() == ShelfState::Ready,
          "explicitly updated collection keeps the relink across reloads");
    const auto before = ShelfCollections::Load(records);
    const auto *confirmed = before.Find("Daily");
    ShelfCollections::SaveCurrent(records, "Daily", stale, confirmed);
    Check(Refused([&] {
            ShelfCollections::SaveCurrent(records, "Daily", relinked, confirmed);
          }) &&
              Refused([&] { ShelfCollections::DeleteSaved(records, *confirmed); }),
          "reject replacement and deletion of a collection changed after confirmation");
    reopened.Remove({moved.string()});
    collections.Remove("Daily");
    collections.Save(records);
    Check(!ShelfCollections::Load(records).Find("Daily") &&
              Read(moved) == "original bytes" && fs::is_symlink(link),
          "removing from Shelf and deleting collection never change originals");
  } catch (const std::exception &e) {
    std::cerr << "FAIL " << e.what() << '\n';
    return 1;
  }
  return 0;
}
