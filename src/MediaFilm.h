// SPDX-License-Identifier: MIT
#pragma once
#include "FilmVisibility.h"
#include "VirtualFile.h"
#include <memory>

class BBitmap;
class BMenuItem;
class BMessage;

namespace Listi {
// Filter a projection, never the scanner's original rows or subtitle lookup.
class MediaFilm {
public:
  static constexpr int Mode() { return 3; }
  bool Visible(bool directory, LocalMediaKind kind) const {
    return VisibleInFilm(directory, kind, visibility);
  }
  bool ShowingAll() const { return visibility == FilmVisibility::AllFiles; }
  void Toggle() {
    visibility = ShowingAll() ? FilmVisibility::VideosOnly : FilmVisibility::AllFiles;
  }

  // The caller supplies a new message and routes it to Toggle() + grid Reset().
  BMenuItem *MenuItem(BMessage *toggle) const;

  // Run only on FileGrid's worker, for a scanner-approved local video.
  // Keep FileGrid's serial check on delivery as well as the cooperative checks.
  static std::unique_ptr<BBitmap> Thumbnail(const std::string &, const TransferControl &);

private:
  FilmVisibility visibility = FilmVisibility::VideosOnly;
};
}
