// SPDX-License-Identifier: MIT
#pragma once
#include "Shelf.h"
#include <ColumnListView.h>
#include <ColumnTypes.h>

namespace Listi {
inline const char *ShelfStateLabel(ShelfState state) {
  switch (state) {
  case ShelfState::Missing:
    return "Unavailable";
  case ShelfState::Replaced:
    return "Replaced";
  case ShelfState::Ambiguous:
    return "Needs relink";
  default:
    return "Ready";
  }
}

class ShelfRow : public BRow {
  ShelfState state;

public:
  std::string path;
  explicit ShelfRow(const ShelfEntry &entry)
      : state(entry.DisplayState()), path(entry.path) {
    const auto slash = path.find_last_of('/');
    SetField(new BStringField(path.substr(slash + 1).c_str()), 0);
    SetField(new BStringField(path.substr(0, slash ? slash : 1).c_str()), 1);
    SetField(new BStringField(ShelfStateLabel(state)), 2);
  }

  bool UpdateState(ShelfState current) {
    if (current == state)
      return false;
    state = current;
    static_cast<BStringField *>(GetField(2))->SetString(ShelfStateLabel(state));
    return true;
  }
};

inline void AddShelfColumns(BColumnListView &rows) {
  rows.AddColumn(new BStringColumn("Name", 145, 72, 500, B_TRUNCATE_MIDDLE), 0);
  rows.AddColumn(new BStringColumn("Original folder", 246, 120, 1000, B_TRUNCATE_MIDDLE), 1);
  rows.AddColumn(new BStringColumn("Status", 96, 80, 200, B_TRUNCATE_END), 2);
}
}
