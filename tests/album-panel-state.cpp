// SPDX-License-Identifier: MIT
#include "AlbumPanelState.h"
#include <cassert>
#include <cstdio>
int main() {
  using namespace Listi;
  static_assert(!std::is_copy_constructible_v<AlbumPanelState>);
  AlbumPanelState left, right;
  MusicSource key{"/fixture/a.flac","original"};
  AlbumRow a{}, b{};
  a.part.path=key.path; a.part.stamp=key.stamp;
  b.part.path="/fixture/b.flac"; b.part.stamp="second";
  for (int i=0; i<100; ++i) {
    auto stale=left.Begin(), other=right.Begin(), live=left.Begin();
    assert(!left.Receive(other,{a}) && !left.Receive(stale,{a}));
    assert(!left.Visible() && !left.Play(live,0,key));
    assert(right.Receive(other,{a}) && left.Receive(live,{a,b}));
    assert(!left.Receive(live,{b}) && left.Visible()->size()==2);
    assert(!left.Play(other,0,key) && !left.Play(stale,0,key));
    auto q=left.Play(live,0,key);
    assert(q && q->tracks.size()==2 && left.Active(b.part)==1);
    auto sorted=left.Begin();
    assert(!left.Active(a.part) && !left.Play(live,0,key));
    assert(left.Receive(sorted,{b,a}) && left.Active(a.part)==1);
    assert(!left.Play(sorted,0,key) && left.Play(sorted,1,key));
    left.Clear();
    assert(!left.Receive(sorted,{a}) && !left.Play(sorted,1,key));
    assert(right.Play(other,0,key) && q->tracks[0].stamp==key.stamp);
    auto empty=left.Begin();
    assert(left.Receive(empty,{}) && left.Visible()->empty() && !left.Receive(empty,{a}));
  }
  puts("PASS 100 panel cycles: stale, cross-panel, duplicate, sort, close, empty, owned queue");
}
