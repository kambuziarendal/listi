// SPDX-License-Identifier: MIT
#pragma once
#include "MediaFolderKind.h"

namespace Listi {
enum class FilmVisibility { VideosOnly, AllFiles };

// Film view only. Use the scanner's result, never an extension or thumbnail
// success. Keep the original listing intact for Files and subtitle discovery.
constexpr bool VisibleInFilm(bool directory, LocalMediaKind contents,
                             FilmVisibility visibility = FilmVisibility::VideosOnly) {
  return directory || contents == LocalMediaKind::Video || visibility == FilmVisibility::AllFiles;
}
}
