// SPDX-License-Identifier: MIT
#pragma once
#include <Message.h>
#include <set>
#include <string>
#include <vector>

// A layout holds IDs only. Executable paths belong to private preferences.
enum class ToolbarDock : int32 { Top, Bottom, Between, Left, Right };
struct ToolbarItem {
  int64 id, command; // fixed bank index or user-action ID (outside built-in range)
  std::string label;
};
struct NamedToolbar {
  int64 id;
  std::string name;
  ToolbarDock dock;
  bool shown;
  std::vector<ToolbarItem> items;
};
struct ToolbarLayout {
  bool customized = false;
  std::vector<NamedToolbar> bars;
  void Load(const BMessage &m);
  void Archive(BMessage &m) const;
};
