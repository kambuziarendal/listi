// SPDX-License-Identifier: MIT
// Focused native BFS test; all history files are confined to this fixture.
#include "FolderHistory.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;
using Listi::HistoryStore;

int main() {
  char path[] = "/boot/home/listi-retention-XXXXXX";
  assert(mkdtemp(path));
  const fs::path root(path), source = root/"source", store = root/"history";
  fs::create_directory(source);
  fs::create_directory(store);
  std::atomic_bool cancel(false);
  HistoryStore writer(source, store);
  auto save = [&](const char *text) {
    std::ofstream(source/"note") << text;
    writer.Save(cancel);
    return std::string(writer.Points().GetString("point", ""));
  };
  const auto first = save("protected bytes");
  const auto middle = save("unprotected bytes");
  const auto latest = save("current bytes");
  const auto before = writer.Points();
  writer.SetProtected(first, true);
  HistoryStore secondWindow(source, store);
  auto rejected = [](auto operation) {
    try { operation(); } catch (const std::runtime_error &) { return true; }
    return false;
  };
  assert(rejected([&] { secondWindow.CleanUp(before); }));
  assert(fs::exists(store/middle));
  auto approved = secondWindow.Points();
  assert(approved.GetBool("protected", 2, false));
  writer.SetProtected(first, false);
  assert(rejected([&] { secondWindow.CleanUp(approved); }));
  writer.SetProtected(first, true);
  approved = secondWindow.Points();
  assert(secondWindow.CleanUp(approved) == 1);
  assert(!fs::exists(store/middle));
  assert(fs::exists(store/first) && fs::exists(store/latest));
  assert(writer.CleanUp(writer.Points()) == 0);
  assert(writer.ReadSavedFile(first, "note", 256) == "protected bytes");
  assert(writer.ReadSavedFile(latest, "note", 256) == "current bytes");
  const auto old = writer.Points();
  const auto newPoint = save("later");
  assert(rejected([&] { secondWindow.CleanUp(old); }));
  assert(fs::exists(store/latest) && fs::exists(store/newPoint));
  HistoryStore readOnly(store);
  assert(rejected([&] { readOnly.SetProtected(first, false); }));
  assert(rejected([&] { readOnly.CleanUp(readOnly.Points()); }));
  fs::remove_all(root);
  puts("PASS protection persists across store handles; cleanup keeps protected and newest; stale reviews rejected; retry and read-only guards.");
}
