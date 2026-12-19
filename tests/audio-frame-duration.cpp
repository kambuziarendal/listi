// SPDX-License-Identifier: MIT
#include "AudioFrameDuration.h"
#include <cassert>
#include <fcntl.h>
#include <cstdio>
#include <sys/stat.h>
using namespace Listi::AudioReader;
int main(int argc, char** argv) {
  assert(argc==2);
  const std::string root=argv[1];
  auto test=[&](const char* file, bool mp3) {
    int fd=open((root+file).c_str(),O_RDONLY);
    struct stat st{};
    assert(fd>=0 && fstat(fd,&st)==0);
    Region input{fd,0,uint64_t(st.st_size)};
    auto start=AfterId3(input);
    auto body=input.Slice(start,input.size-start);
    auto ms=FrameDuration(body);
    assert(ms>=1900 && ms<=2100);
    assert(!FrameDuration(body.Slice(0,6)));
    if (mp3) assert(!FrameDuration(body.Slice(0,64)));
    else {
      assert(!FrameDuration(body.Slice(0,body.size-1)));
      assert(!FrameDuration({fd,0,262145}));
    }
    assert(!FrameDuration(body.Slice(1,body.size-1)));
    close(fd);
  };
  test("/id3v23art-mp3/id3v23art.mp3",true);
  test("/raw-aac/raw.aac",false);
  puts("PASS Xing/Info and ADTS, invalid sync, impossible frame count, short extent and budget");
}
