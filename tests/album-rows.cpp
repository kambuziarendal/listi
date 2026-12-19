// SPDX-License-Identifier: MIT
#include "AlbumRows.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#ifndef __HAIKU__
#include <clocale>
#include <cwchar>
#include <cwctype>
// Local test adapter only. Native builds use Haiku's BUnicodeChar.
uint32_t BUnicodeChar::ToLower(uint32_t c) { return std::towlower(c); }
void BUnicodeChar::ToUTF8(uint32_t c, char** out) {
  std::mbstate_t state{};
  size_t n = std::wcrtomb(*out, c, &state);
  assert(n <= 4);
  *out += n;
}
#endif

int main() {
  using namespace Listi;
#ifndef __HAIKU__
  assert(std::setlocale(LC_CTYPE, "C.UTF-8"));
#endif
  Album source;
  for (int i = 0; i < 5000; ++i) {
    AlbumTrack t;
    t.source = {"/test/" + std::to_string(i) + ".flac", "stamp" + std::to_string(i)};
    t.tags.artist = i%2 ? "Åse" : "Bjørn";
    t.tags.album = i%4 < 2 ? "Øya" : "Fjell";
    t.tags.title = i ? "Sang " + std::to_string(i) : "";
    t.tags.durationMs = 5000-i;
    t.tags.disc = i/100+1;
    t.tags.track = i%100+1;
    source.tracks.push_back(std::move(t));
  }
  auto start = std::chrono::steady_clock::now();
  auto rows = AlbumRows(source,"","","",AlbumOrder::Original,false);
  assert(rows.size()==5000 && rows.front().part.title=="0.flac");
  const auto clicked = source.tracks[1].source;
  auto queue = AlbumQueue(rows,1,clicked);
  assert(queue && queue->index==1 && queue->tracks.size()==5000);
  for(size_t i=0; i<rows.size(); ++i) {
    assert(queue->tracks[i].path==source.tracks[i].source.path);
    assert(queue->tracks[i].stamp==source.tracks[i].source.stamp);
  }
  assert(ActiveAlbumRow(rows, queue->tracks[0]) == 0);
  assert(ActiveAlbumRow(rows, queue->tracks[1]) == 1);
  assert(ActiveAlbumRow(rows, queue->tracks[2]) == 2);
  assert(!ActiveAlbumRow(rows, {}));
  auto playing = queue->tracks[1];
  playing.title = "new label";
  assert(ActiveAlbumRow(rows, playing) == 1);
  auto wrong = playing;
  wrong.stamp = "replacement";
  assert(!ActiveAlbumRow(rows, wrong));
  rows.push_back(rows[1]);
  assert(!ActiveAlbumRow(rows, playing));
  rows = AlbumRows(source,"Åse","Øya","åSE",AlbumOrder::Number,true);
  assert(rows.size()==1250 && rows.front().part.track==98 && rows.front().part.disc==50);
  assert(ActiveAlbumRow(rows, playing) == 1249);
  assert(!ActiveAlbumRow(rows, queue->tracks[2]));
  assert(!AlbumQueue(rows,1,clicked));
  assert(!AlbumQueue(rows,rows.size(),clicked));
  assert(!AlbumQueue({},0,clicked));
  auto last = AlbumQueue(rows,1249,clicked);
  assert(last && last->index==1249 && last->tracks.back().path==clicked.path);
  rows.back().part.stamp="replacement";
  assert(!ActiveAlbumRow(rows, playing));
  assert(!AlbumQueue(rows,1249,clicked));
  assert(last->tracks.back().stamp==clicked.stamp);
  rows=AlbumRows(source,"","","ØYA",AlbumOrder::Duration,false);
  assert(ActiveAlbumRow(rows, playing) == 2498);
  assert(rows.size()==2500 && rows[0].durationMs<rows[1].durationMs);
  rows=AlbumRows(source,"","","0.FLAC",AlbumOrder::Title,false);
  assert(rows.size()==1);
  rows.front().part.stamp.clear();
  assert(!AlbumQueue(rows,0,{rows.front().part.path,""}));
  assert(AlbumRows(source,"","","no matches",AlbumOrder::Artist,false).empty());
  const auto elapsed=std::chrono::steady_clock::now()-start;
  printf("PASS 5000 rows, filters, order, selection, stale stamp, owned queue, active track; total %lld us\n",
         (long long)std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count());
}
