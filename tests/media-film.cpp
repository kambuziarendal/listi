// SPDX-License-Identifier: MIT
// Platform stand-ins for media-film.py. No real codec, worker or window.
#include "MediaFilm.h"
#include "Subtitles.h"
#include <cassert>

#define B_TRANSLATE(label) label
struct BBitmap {};
struct BMessage {};
struct BMenuItem {
  BMenuItem(const char *, BMessage *) {}
  void SetMarked(bool value) { marked = value; }
  bool marked = false;
};

using namespace Listi;
static int generation = 1, calls = 0;
std::unique_ptr<BBitmap> LoadLocalVideoThumbnail(const std::string &path, const TransferControl &, int size) {
  ++calls;
  assert(size == 128);
  if (path == "/broken")
    throw std::runtime_error("decode failed");
  if (path == "/late")
    ++generation;
  return std::make_unique<BBitmap>();
}

int main(int argc, char **argv) {
  assert(argc == 2);
  MediaFilm film;
  assert(film.Mode() == 3);
  using Kind = LocalMediaKind;
  const std::string base = std::string(argv[1]) + "/colors";
  for (bool all : {false, true, false}) {
    std::unique_ptr<BMenuItem> item(film.MenuItem(nullptr));
    assert(item->marked == all);
    assert(film.Visible(true, Kind::Other));
    assert(film.Visible(false, Kind::Video));
    assert(film.Visible(false, Kind::Other) == all);
    assert(film.Visible(false, Kind::Audio) == all);
    const auto match = MatchingSrt(base + ".mkv");
    assert(match == base + ".Srt");
    assert(SubtitleAt(LoadSrt(match), 1500) == "Hidden");
    film.Toggle();
  }
  TransferControl c;
  c.proceed = [] { return generation == 1; };
  assert(!film.Thumbnail("remote://example", c) && !calls);
  for (int i = 0; i < 200; ++i)
    assert(film.Thumbnail("/movie" + std::to_string(i), c));
  assert(!film.Thumbnail("/broken", c) && film.Visible(false, Kind::Video));
  for (auto path : {"/late", "/cancelled"}) {
    try {
      film.Thumbnail(path, c);
      assert(false);
    } catch (const Cancelled &) {
    }
  }
  assert(calls == 202);
}
