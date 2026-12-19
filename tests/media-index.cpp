// SPDX-License-Identifier: MIT
#include "MediaIndex.h"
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
  using K = MediaFolderKind;
#ifndef __HAIKU__
  assert(std::setlocale(LC_CTYPE,"C.UTF-8"));
#endif
  MediaIndex x,y;
  MediaIndex::Item a{"Åse", "Twin", "Øya", 1, 1, 1234};
  assert(!x.Register(0,K::Music) && !x.Register(1,K::Foreign) && !x.Begin(1));
  assert(y.Register(1,K::Music));
  const K kinds[] = {K::Music,K::Music,K::Audiobook,K::Podcast,K::Movies,K::Series};
  unsigned id = 0;
  for (auto kind : kinds) {
    assert(x.Register(++id,kind) && !x.Register(id,K::Podcast));
    auto old = x.Begin(id), live = x.Begin(id);
    assert(!x.Publish(id,old,{a}) && !x.Publish(id+1,live,{a}));
    assert(!y.Publish(id,live,{a}) && x.Publish(id,live,{a}) && !x.Publish(id,live,{}));
  }
  auto counts = [&](K kind, const char* term, int total, int offline) {
    x.Search(kind,term,[&](unsigned, bool available, const MediaIndex::Item& item) {
      assert(item.title == "Øya"); --total;
      if (!available) --offline;
    });
    assert(total == 0 && offline == 0);
  };
  counts(K::Music,"øya",2,0);
  counts(K::Video,"ÅSE",2,0);
  counts(K::Podcast,"twin",1,0);
  counts(K::Audiobook,"",1,0);
  assert(x.Select(K::Music,2) && x.Select(K::Video,5) && !x.Select(K::Podcast,2));
  assert(x.Selection(K::Music)==2 && x.Selection(K::Video)==5);
  auto pending = x.Begin(2);
  x.Disconnect(2);
  assert(!x.Publish(2,pending,{}));
  counts(K::Music,"",1,1);
  auto stale = x.Begin(2);
  assert(x.Forget(2) && x.Register(2,K::Music) && !x.Publish(2,stale,{a}));
  assert(!x.Selection(K::Music) && x.Selection(K::Video)==5);
  counts(K::Music,"",1,0);
  auto fresh = x.Begin(1);
  assert(x.Publish(1,fresh,{}));
  counts(K::Music,"",0,0);
  puts("PASS four views, isolated selection, twins, offline, forget, stale and empty refresh");
}
