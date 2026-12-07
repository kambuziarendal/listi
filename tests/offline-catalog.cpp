// SPDX-License-Identifier: MIT
#include "OfflineCatalog.h"
#include <Application.h>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <unistd.h>

int main() {
  BApplication app("application/x-vnd.Listi-OfflineCatalogTest");
  namespace fs = std::filesystem;
  char temporary[] = "/boot/home/listi-catalog-test-XXXXXX";
  if (!mkdtemp(temporary)) return 1;
  const fs::path work(temporary), source = work / "archive", saved = work / "catalog";
  int failed = 0;
  auto check = [&](bool ok, const char *label) {
    std::cout << (ok ? "PASS " : "FAIL ") << label << std::endl;
    failed += !ok;
  };
  try {
    fs::create_directories(source / "match-folder");
    std::ofstream(source / "one-MATCH.txt") << "first";
    std::ofstream(source / "match-folder/two-match.txt") << "second";
    std::ofstream(source / "match-folder/other.txt") << "control";
    fs::create_symlink(source / "one-MATCH.txt", source / "match-link");
    auto captured = Listi::OfflineCatalog::Capture(source.string(), [] { return true; });
    check(captured.SourcePresent() && captured.names.size() == 3, "regular files only");
    captured.Save(saved.string());
    fs::rename(source, work / "detached");
    auto read = Listi::OfflineCatalog::Read(saved.string());
    auto expected = std::vector<std::string>{
        (source / "match-folder/two-match.txt").string(), (source / "one-MATCH.txt").string()};
    check(!read.SourcePresent() && read.Matches("MATCH") == expected, "offline lookup uses filenames, not folder names");
    fs::create_directory(source);
    check(!read.SourcePresent() && read.Matches("absent").empty(), "replacement folder is not the catalog source");
    bool refused = false;
    try {
      Listi::OfflineCatalog::Capture(source.string(), [] { return true; }, &read).Save(saved.string());
    } catch (const std::exception &) { refused = true; }
    check(refused && Listi::OfflineCatalog::Read(saved.string()).Matches("match") == expected,
          "refresh refuses a replacement source and retains saved names");
    fs::remove(source);
    fs::rename(work / "detached", source);
    fs::rename(source / "one-MATCH.txt", source / "new-name.txt");
    fs::remove(source / "match-folder/two-match.txt");
    auto refresh = Listi::OfflineCatalog::Capture(source.string(), [] { return true; }, &read);
    refresh.Save(saved.string());
    auto reopened = Listi::OfflineCatalog::Read(saved.string());
    check(reopened.SourcePresent() && reopened.Matches("match").empty() &&
          reopened.Matches("new-name") == std::vector<std::string>{(source / "new-name.txt").string()},
          "refresh persists new names and drops missing names after original returns");
    auto differentMount = reopened;
    ++differentMount.device;
    check(!reopened.volumeKey.empty() && differentMount.SourcePresent(),
          "BFS proof accepts the same source despite a different recorded mount ID");
    differentMount.volumeKey += "-different";
    check(!differentMount.SourcePresent(), "different volume proof rejected");
    differentMount.volumeKey.clear();
    check(!differentMount.SourcePresent(), "legacy source without proof rejects changed device");
    bool stopped = false;
    try {
      Listi::OfflineCatalog::Capture(source.string(), [] { return false; }).Save(saved.string());
    } catch (const std::exception &) { stopped = true; }
    check(stopped && Listi::OfflineCatalog::Read(saved.string()).names == reopened.names,
          "cancelled replacement retains earlier snapshot");
  } catch (const std::exception &e) {
    std::cerr << e.what() << std::endl;
    ++failed;
  }
  fs::remove_all(work);
  return failed ? 1 : 0;
}
