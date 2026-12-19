// SPDX-License-Identifier: MIT
#pragma once
#include "AudioMetadataInternal.h"

namespace Listi::AudioReader {
// After the ID3 prefix. Never estimate a VBR duration from the first bitrate.
inline int64_t FrameDuration(Region audio) {
  uint8_t h[7];
  if (!audio.Read(0, h, sizeof h) || h[0]!=0xff) return 0;
  if ((h[1]&0xf6)==0xf0) {
    // Bound work on the metadata path. Leave longer ADTS streams to Media Kit.
    constexpr uint32_t rates[]{96000,88200,64000,48000,44100,32000,24000,
                               22050,16000,12000,11025,8000,7350};
    const unsigned rate=(h[2]>>2)&15;
    if (rate>=13 || (h[2]>>6)!=1) return 0; // AAC LC
    const auto data=audio.Load(256*1024);
    uint64_t samples=0;
    for (size_t p=0;p<data.size();) {
      const auto* f=data.data()+p;
      if (data.size()-p<7 || f[0]!=0xff || (f[1]&0xf6)!=0xf0 ||
          (f[2]&0xfc)!=(h[2]&0xfc)) return 0;
      const size_t length=((f[3]&3)<<11)|(f[4]<<3)|(f[5]>>5);
      if (length<=(f[1]&1?7u:9u) || length>data.size()-p) return 0;
      samples+=1024*((f[6]&3)+1);
      p+=length;
    }
    return Milliseconds(samples,rates[rate]);
  }
  const unsigned version=(h[1]>>3)&3, rate=(h[2]>>2)&3, bitrate=h[2]>>4;
  if ((h[1]&0xe6)!=0xe2 || version==1 || rate==3 || !bitrate || bitrate==15) return 0;
  const bool mono=(h[3]>>6)==3, mpeg1=version==3;
  const unsigned offset=4+(h[1]&1?0:2)+(mpeg1?(mono?17:32):(mono?9:17));
  uint8_t x[12];
  if (!audio.Read(offset,x,sizeof x) || (memcmp(x,"Xing",4) && memcmp(x,"Info",4)) ||
      !(x[7]&1)) return 0;
  constexpr unsigned rates[]{44100,48000,32000};
  const unsigned hz=rates[rate]/(mpeg1?1:version==2?2:4);
  const auto frames=BE(x+8,4);
  if (frames>audio.size/24) return 0; // Even an 8 kbit/s MPEG-2 frame needs 24 bytes.
  return Milliseconds(frames*(mpeg1?1152:576),hz);
}
}
