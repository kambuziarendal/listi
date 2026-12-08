// SPDX-License-Identifier: MIT
#include "LinkedPanels.h"
#include "DisplayPathBytes.h"
#include "Pane.h"
#include "UnavailableVolume.h"
#include "ViewVisibility.h"
#include <Catalog.h>
#include <Volume.h>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <limits.h>
#include <sys/stat.h>

#define B_TRANSLATION_CONTEXT "Linked panels"
namespace Listi {
const char *LinkPanelLabel() { return B_TRANSLATE("Link panel roots"); }
const char *ReturnRootsLabel() { return B_TRANSLATE("Return to linked roots"); }

namespace {
using Identity = std::pair<int64_t, int64_t>;
int FolderAt(const std::string &path, Identity &identity) {
  if (InterruptedVolumes().ContainsResolved(path))
    return EIO;
  char resolved[PATH_MAX];
  if (!realpath(path.c_str(), resolved))
    return errno;
  // Don't let an alias in one tree send the other panel outside its root.
  if (path != resolved)
    return ELOOP;
  struct stat st;
  if (stat(resolved, &st) != 0)
    return errno;
  if (!S_ISDIR(st.st_mode)) return ENOTDIR;
  BVolume vol(st.st_dev);
  if (vol.InitCheck() != B_OK || vol.IsShared())
    return ENOTSUP;
  identity = {st.st_dev, st.st_ino};
  return 0;
}

int64 LastVisit(const LinkedPanels::Panels &panes) {
  return std::max(panes[0]->NavigationIntent(), panes[1]->NavigationIntent());
}
}

LinkedPanels::LinkedPanels() : BStringView("linked panel status", "") {
  SetTruncation(B_TRUNCATE_MIDDLE);
  Hide();
}

void LinkedPanels::Status(const char *label, const std::string &path) {
  std::string text = label;
  if (!path.empty())
    text += " " + DisplayPathBytes(path);
  SetText(text.c_str());
  SetToolTip(text.c_str());
}

void LinkedPanels::Link(const Panels &panes, const Tabs &tabs) {
  std::array<Folder, 2> chosen;
  for (int i = 0; i < 2; ++i) {
    auto &folder = chosen[i];
    folder.path = panes[i]->Path();
    if (!panes[i]->LocationValid() || folder.path.empty() || folder.path.front() != '/' ||
        FolderAt(folder.path, folder.id) != 0 || folder.id != panes[i]->FolderIdentity()) {
      panes[i]->ShowStatus(B_TRANSLATE("Open a local folder in each panel before linking."));
      return;
    }
  }
  roots = std::move(chosen);
  linkedTabs = tabs;
  handled = LastVisit(panes);
  SetViewVisible(this, true);
  Status(B_TRANSLATE("Panel roots linked."));
}

void LinkedPanels::Unlink() {
  roots = {};
  expected = {};
  SetViewVisible(this, false);
}

bool LinkedPanels::RootsAvailable() {
  for (const auto &root : roots) {
    Identity now;
    if (FolderAt(root.path, now) != 0 || now != root.id) {
      Status(B_TRANSLATE("Linked root unavailable or replaced:"), root.path);
      return false;
    }
  }
  return true;
}

void LinkedPanels::Navigate(const Panels &panes, int side, const Folder &folder) {
  auto &peer = *panes[side];
  if (peer.LocationValid() && folder.path == peer.Path() && folder.id == peer.FolderIdentity())
    return;
  expected[side] = folder;
  peer.NavigateVerifiedFolder(folder.path, folder.id);
  // A mirrored scan is never the origin of another mirror.
  handled = LastVisit(panes);
}

void LinkedPanels::Return(const Panels &panes) {
  if (!Active() || !RootsAvailable()) return;
  expected = {};
  handled = LastVisit(panes);
  Status(B_TRANSLATE("Panel roots linked."));
  for (int side = 0; side < 2; ++side)
    Navigate(panes, side, roots[side]);
}

void LinkedPanels::Update(const Panels &panes, const Tabs &tabs, bool visibleFiles) {
  if (!Active()) return;
  if (!visibleFiles || tabs != linkedTabs) {
    Unlink();
    return;
  }
  const int side = panes[1]->NavigationIntent() > panes[0]->NavigationIntent() ? 1 : 0;
  const auto &origin = *panes[side];
  if (origin.NavigationIntent() == handled) {
    for (int i = 0; i < 2; ++i) {
      auto &pending = expected[i];
      if (pending.path.empty() || panes[i]->IsScanning()) continue;
      if (!panes[i]->LocationValid() || pending.path != panes[i]->Path() ||
          pending.id != panes[i]->FolderIdentity())
        Status(B_TRANSLATE("Linked folder changed or could not be opened:"), pending.path);
      pending = {};
    }
    return;
  }
  // Only the latest user navigation may drive the pair, regardless of which
  // asynchronous scan finishes first. Refresh/selection changes are not visits.
  expected = {};
  if (origin.IsScanning()) return;
  handled = origin.NavigationIntent();
  if (!origin.LocationValid()) {
    Status(B_TRANSLATE("Folder did not open; other panel unchanged."));
    return;
  }
  if (!RootsAvailable()) return;
  std::string path = origin.Path();
  std::string prefix = roots[side].path;
  if (prefix.back() != '/') prefix += '/';
  std::string counterpart = roots[1-side].path;
  if (path != roots[side].path) {
    if (path.compare(0, prefix.size(), prefix) != 0) {
      Status(B_TRANSLATE("Outside linked root; other panel unchanged."));
      return;
    }
    if (counterpart.back() != '/') counterpart += '/';
    counterpart += path.substr(prefix.size());
  }
  Folder target{counterpart};
  Identity current;
  if (FolderAt(path, current) != 0 || current != origin.FolderIdentity()) {
    Status(B_TRANSLATE("Source folder changed or is not local:"), path);
    return;
  }
  const int error = FolderAt(counterpart, target.id);
  if (error != 0) {
    Status(error == ENOENT || error == ENOTDIR ? B_TRANSLATE("Counterpart folder missing:")
                                               : B_TRANSLATE("Counterpart unavailable or not a local folder:"),
           counterpart);
    return;
  }
  Status(B_TRANSLATE("Panel roots linked."));
  Navigate(panes, 1-side, target);
}
}
