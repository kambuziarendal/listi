// SPDX-License-Identifier: MIT
#pragma once
#include <Bitmap.h>
#include <View.h>
#include <algorithm>
#include <string>

namespace {
struct PdfPaint {
  int red = -1, blue = -1;
  bool swatches = false, redInk = false, blueInk = false, blackInk = false;
  std::string caption;
};
thread_local PdfPaint *capture = nullptr;
}

extern "C" void __real__ZN5BView10DrawBitmapEPK7BBitmap5BRectS3_(
    BView *, const BBitmap *, BRect, BRect);
extern "C" void __wrap__ZN5BView10DrawBitmapEPK7BBitmap5BRectS3_(
    BView *view, const BBitmap *bitmap, BRect src, BRect dst) {
  if (capture) {
    const auto bytes = static_cast<const uint8 *>(bitmap->Bits());
    capture->red = bytes[2];
    capture->blue = bytes[0];
    if (capture->swatches) {
      for (int y = 0; y <= bitmap->Bounds().IntegerHeight(); y += 3) {
        for (int x = 0; x <= bitmap->Bounds().IntegerWidth(); x += 3) {
          const auto* pixel = bytes + y * bitmap->BytesPerRow() + x * 4;
          capture->redInk |= pixel[2] > 220 && pixel[1] < 40 && pixel[0] < 40;
          capture->blueInk |= pixel[0] > 220 && pixel[1] < 40 && pixel[2] < 40;
          capture->blackInk |= std::max({pixel[0],pixel[1],pixel[2]}) < 60;
        }
      }
    }
  }
  __real__ZN5BView10DrawBitmapEPK7BBitmap5BRectS3_(view, bitmap, src, dst);
}
extern "C" void __real__ZN5BView10DrawStringEPKc6BPointP16escapement_delta(
    BView *, const char *, BPoint, escapement_delta *);
extern "C" void __wrap__ZN5BView10DrawStringEPKc6BPointP16escapement_delta(
    BView *view, const char *text, BPoint point, escapement_delta *delta) {
  if (capture)
    capture->caption += text;
  __real__ZN5BView10DrawStringEPKc6BPointP16escapement_delta(view, text, point, delta);
}
