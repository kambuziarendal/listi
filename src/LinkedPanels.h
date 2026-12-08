// SPDX-License-Identifier: MIT
#pragma once
#include <StringView.h>
#include <array>
#include <cstdint>
#include <string>
#include <utility>

class Pane;
namespace Listi {
constexpr uint32 kLinkPanelRoots = 'lkpr', kReturnLinkedRoots = 'lkrr';
const char *LinkPanelLabel();
const char *ReturnRootsLabel();

// Window-local navigation only. Never pass these roots to file operations.
class LinkedPanels : public BStringView {
public:
  using Panels = std::array<Pane *, 2>;
  using Tabs = std::array<int64, 2>;
  LinkedPanels();
  bool Active() const { return !roots[0].path.empty(); }
  void Link(const Panels &, const Tabs &);
  void Unlink();
  void Update(const Panels &, const Tabs &, bool visibleFiles);
  void Return(const Panels &);

private:
  using Identity = std::pair<int64_t, int64_t>;
  struct Folder {
    std::string path;
    Identity id{-1, -1};
  };
  std::array<Folder, 2> roots{}, expected{};
  Tabs linkedTabs{};
  int64 handled = 0;
  bool RootsAvailable();
  void Navigate(const Panels &, int side, const Folder &);
  void Status(const char *, const std::string &path = {});
};
}
