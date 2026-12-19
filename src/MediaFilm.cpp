// SPDX-License-Identifier: MIT
#include "MediaFilm.h"
#include "ImagePreview.h"
#include <Bitmap.h>
#include <Catalog.h>
#include <MenuItem.h>

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MediaFilm"

namespace Listi {
BMenuItem *MediaFilm::MenuItem(BMessage *toggle) const {
  auto item = new BMenuItem(B_TRANSLATE("Show all files"), toggle);
  item->SetMarked(ShowingAll());
  return item;
}

std::unique_ptr<BBitmap> MediaFilm::Thumbnail(const std::string &path, const TransferControl &c) {
  c.Check();
  if (path.empty() || path.front() != '/' || path.find('\0') != std::string::npos)
    return {};
  std::unique_ptr<BBitmap> bitmap;
  try {
    bitmap = LoadLocalVideoThumbnail(path, c, 128);
  } catch (const Cancelled &) {
    throw;
  } catch (const std::exception &) {
    // Leave the grid's placeholder in place. Never hide a row on decode failure.
  }
  c.Check();
  return bitmap;
}
}
