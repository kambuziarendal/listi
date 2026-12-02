// SPDX-License-Identifier: MIT
#include "AudioMetadataInternal.h"

namespace Listi::AudioReader {
namespace {
struct Atom {
  std::string type;
  Region data{-1, 0, 0};
  explicit operator bool() const { return data.fd >= 0; }
};

// Iterate ISO base media box headers by offset. A malformed child invalidates
// the remainder of its parent, not any separately bounded sibling container.
std::vector<Atom> Boxes(Region parent, uint64_t at = 0, size_t limit = 4096) {
  std::vector<Atom> out;
  uint8_t header[16];
  while (at < parent.size && out.size() < limit && parent.Read(at, header, 8)) {
    uint64_t len = BE(header, 4), headerSize = 8;
    if (!len)
      len = parent.size - at;
    else if (len == 1) {
      if (!parent.Read(at + 8, header + 8, 8))
        break;
      headerSize = 16;
      len = BE(header + 8, 8);
    }
    if (len < headerSize || !parent.Has(at, len))
      break;
    out.push_back({std::string(reinterpret_cast<char *>(header + 4), 4),
                   parent.Slice(at + headerSize, len - headerSize)});
    at += len;
  }
  return out;
}
Atom Child(const std::vector<Atom> &siblings, const char *name) {
  for (const auto &atom : siblings)
    if (atom.type == name)
      return atom;
  return {};
}
uint64_t UInt(Region r, size_t pos, size_t n) {
  uint8_t bytes[8];
  return r.Read(pos, bytes, n) ? BE(bytes, n) : 0;
}

void Tags(Region meta, AudioMetadata &info, bool artwork) {
  // iTunes/ISO metadata is a FullBox, QuickTime also permits the older plain meta.
  auto ilst = Child(Boxes(meta, 4), "ilst");
  if (!ilst)
    ilst = Child(Boxes(meta), "ilst");
  for (const auto &item : Boxes(ilst.data)) {
    const auto data = Child(Boxes(item.data), "data");
    if (!data || data.data.size < 8)
      continue;
    const auto value = data.data.Slice(8, data.data.size - 8);
    const auto &key = item.type;
    if (key == "covr") {
      info.pictureSeen = true;
      const auto type = UInt(data.data, 0, 4);
      if (artwork && info.tags.cover.empty() && (type == 13 || type == 14))
        info.tags.cover = value.Load(MaxCover);
    } else if (key == "trkn" || key == "disk") {
      const int n = UInt(value, 2, 2);
      if (key == "trkn")
        info.tags.track = n;
      else
        info.tags.disc = n;
    } else {
      const char *field = key == "\251nam"   ? "TITLE"
                          : key == "\251ART" ? "ARTIST"
                          : key == "aART"    ? "ALBUMARTIST"
                          : key == "\251alb" ? "ALBUM"
                          : key == "\251day" ? "DATE"
                          : key == "tvsh"    ? "SHOW"
                          : key == "\251aut" ? "AUTHOR"
                                             : nullptr;
      if (!field || UInt(data.data, 0, 4) != 1)
        continue; // UTF-8 text
      auto bytes = value.Load(MaxText);
      Field(info, field, Text(bytes.data(), bytes.size()));
    }
  }
}

std::vector<AudioChapter> NeroChapters(Region chpl) {
  // Full box version 1 has an additional reserved word (ffmpeg/Nero); version 0 does not.
  uint8_t version;
  if (!chpl.Read(0, &version, 1) || version > 1)
    return {};
  uint64_t pos = version ? 8 : 4;
  uint8_t count;
  if (!chpl.Read(pos++, &count, 1))
    return {};
  std::vector<AudioChapter> out;
  for (unsigned i = 0; i < count; ++i) {
    uint8_t header[9];
    if (!chpl.Read(pos, header, 9))
      return {};
    pos += 9;
    const int64_t ms = Milliseconds(BE(header, 8), 10000000);
    const unsigned n = header[8];
    uint8_t name[255];
    if (!chpl.Read(pos, name, n) || (!out.empty() && ms <= out.back().startMs))
      return {};
    pos += n;
    out.push_back({ms, Text(name, n)});
  }
  return out;
}

struct Track {
  uint32_t id = 0, scale = 0;
  uint64_t duration = 0;
  std::string handler, sampleType;
  std::vector<uint32_t> chapterIds;
  std::vector<Atom> samples;
  Region edits{-1, 0, 0};
};
Track ReadTrack(Region data) {
  Track t;
  const auto children = Boxes(data);
  const auto tkhd = Child(children, "tkhd");
  t.id = UInt(tkhd.data, UInt(tkhd.data, 0, 1) == 1 ? 20 : 12, 4);
  t.edits = Child(Boxes(Child(children, "edts").data), "elst").data;
  auto chap =
      Child(Boxes(Child(children, "tref").data), "chap").data.Load(1024);
  for (size_t i = 0; i + 4 <= chap.size(); i += 4)
    t.chapterIds.push_back(BE(&chap[i], 4));
  const auto mdia = Boxes(Child(children, "mdia").data);
  const auto mdhd = Child(mdia, "mdhd");
  const bool v1 = UInt(mdhd.data, 0, 1) == 1;
  t.scale = UInt(mdhd.data, v1 ? 20 : 12, 4);
  t.duration = UInt(mdhd.data, v1 ? 24 : 16, v1 ? 8 : 4);
  char handler[4];
  if (Child(mdia, "hdlr").data.Read(8, handler, 4))
    t.handler.assign(handler, 4);
  const auto minf = Boxes(Child(mdia, "minf").data);
  t.samples = Boxes(Child(minf, "stbl").data);
  const auto entries = Boxes(Child(t.samples, "stsd").data, 8, 64);
  if (!entries.empty())
    t.sampleType = entries.front().type;
  return t;
}

// Map a conventional edit list (optional initial gap + one rate-1 media edit)
// onto the presentation timeline. Do not manufacture chapter times for complex edits.
bool EditOffset(const Track &t, uint32_t movieScale, int64_t &offset) {
  if (t.edits.fd < 0)
    return true;
  const bool v1 = UInt(t.edits, 0, 1) == 1;
  const uint32_t count = UInt(t.edits, 4, 4);
  const size_t width = v1 ? 8 : 4, stride = width * 2 + 4;
  if (!count || count > 2 || !t.edits.Has(8, count * stride))
    return false;
  for (uint32_t i = 0; i < count; ++i) {
    size_t pos = 8 + i * stride;
    uint64_t duration = UInt(t.edits, pos, width),
             media = UInt(t.edits, pos + width, width);
    if (UInt(t.edits, pos + width * 2, 4) != 65536)
      return false;
    if (media == (v1 ? UINT64_MAX : UINT32_MAX)) {
      if (i || count != 2 || !movieScale)
        return false;
      offset = Milliseconds(duration, movieScale);
    } else {
      if (i + 1 != count ||
          media > (v1 ? uint64_t(INT64_MAX) : uint64_t(INT32_MAX)))
        return false;
      offset -= Milliseconds(media, t.scale);
    }
  }
  return true;
}

struct Sample {
  uint32_t size = 0;
  int64_t time = 0;
};
std::vector<Sample> ChapterSamples(const Track &t, uint32_t movieScale) {
  const auto sizes = Child(t.samples, "stsz").data;
  const auto times = Child(t.samples, "stts").data;
  uint32_t count = UInt(sizes, 8, 4), constant = UInt(sizes, 4, 4),
           runs = UInt(times, 4, 4);
  if (!t.scale || !count || count > MaxChapters || !runs || runs > count ||
      (!constant && !sizes.Has(12, 4ULL * count)) || !times.Has(8, 8ULL * runs))
    return {};
  int64_t offset = 0;
  if (!EditOffset(t, movieScale, offset))
    return {};
  std::vector<Sample> out;
  uint64_t ticks = 0;
  for (uint32_t i = 0; i < runs; ++i) {
    const uint32_t n = UInt(times, 8 + i * 8, 4),
                   delta = UInt(times, 12 + i * 8, 4);
    if (!n || n > count - out.size())
      return {};
    for (uint32_t j = 0; j < n; ++j) {
      const auto size =
          constant ? constant : UInt(sizes, 12 + 4 * out.size(), 4);
      const auto time = Milliseconds(ticks, t.scale);
      if (size < 2 || size > 65536 || (offset > 0 && time > INT64_MAX - offset))
        return {};
      out.push_back({uint32_t(size), time + offset});
      ticks += delta;
    }
  }
  return out.size() == count ? out : std::vector<Sample>{};
}

std::vector<AudioChapter> TextChapters(Region file, const Track &t,
                                       uint32_t movieScale) {
  // QuickTime chapter tracks are *referenced* timed text samples, not arbitrary subtitles.
  if (t.sampleType != "text" && t.sampleType != "tx3g")
    return {};
  const auto samples = ChapterSamples(t, movieScale);
  if (samples.empty())
    return {};
  const auto sc = Child(t.samples, "stsc").data;
  auto co = Child(t.samples, "stco").data;
  size_t w = 4;
  if (co.fd < 0) {
    co = Child(t.samples, "co64").data;
    w = 8;
  }
  const uint32_t runs = UInt(sc, 4, 4), chunks = UInt(co, 4, 4);
  if (!runs || !chunks || chunks > samples.size() || runs > chunks ||
      !sc.Has(8, runs * 12ULL) || !co.Has(8, chunks * w) || UInt(sc, 8, 4) != 1)
    return {};
  std::vector<AudioChapter> out;
  uint32_t run = 0;
  for (uint32_t chunk = 1; chunk <= chunks; ++chunk) {
    if (run + 1 < runs && UInt(sc, 8 + (run + 1) * 12, 4) == chunk)
      ++run;
    const uint32_t per = UInt(sc, 12 + run * 12, 4);
    if (!per || per > samples.size() - out.size() ||
        UInt(sc, 16 + run * 12, 4) != 1)
      return {};
    uint64_t offset = UInt(co, 8 + (chunk - 1) * w, w);
    for (uint32_t j = 0; j < per; ++j) {
      const auto &sample = samples[out.size()];
      if (!file.Has(offset, sample.size))
        return {};
      auto data = file.Slice(offset, sample.size);
      const auto n = UInt(data, 0, 2);
      if (!data.Has(2, n))
        return {};
      auto text = data.Slice(2, n).Load(MaxText);
      const int64_t ms = std::max<int64_t>(sample.time, 0);
      if (!out.empty() && ms <= out.back().startMs)
        return {};
      std::string title;
      if (text.size() >= 2 &&
          (BE(text.data(), 2) == 0xfeff || BE(text.data(), 2) == 0xfffe)) {
        const auto decoded = DecodeID3Text(
            {reinterpret_cast<const char *>(text.data()), text.size()}, 1);
        title = Text(reinterpret_cast<const uint8_t *>(decoded.data()),
                     decoded.size());
      } else
        title = Text(text.data(), text.size());
      out.push_back({ms, std::move(title)});
      offset += sample.size;
    }
  }
  return out.size() == samples.size() ? out : std::vector<AudioChapter>{};
}
}

void Mp4(Region file, AudioMetadata &info, bool artwork) {
  const auto top = Boxes(file);
  const auto moov = Boxes(Child(top, "moov").data);
  const auto mvhd = Child(moov, "mvhd").data;
  const bool v1 = UInt(mvhd, 0, 1) == 1;
  const uint32_t movieScale = UInt(mvhd, v1 ? 20 : 12, 4);
  std::vector<Track> tracks;
  for (const auto &box : moov)
    if (box.type == "trak" && tracks.size() < 128)
      tracks.push_back(ReadTrack(box.data));
  const auto audio =
      std::find_if(tracks.begin(), tracks.end(), [](const Track &t) {
        return t.handler == "soun" && !t.sampleType.empty();
      });
  if (audio == tracks.end())
    return;
  info.valid = true;
  info.format = audio->sampleType == "mp4a"   ? "MPEG-4 audio"
                : audio->sampleType == "alac" ? "Apple Lossless"
                                              : "MP4 audio";
  info.tags.durationMs =
      Milliseconds(UInt(mvhd, v1 ? 24 : 16, v1 ? 8 : 4), movieScale);
  if (!info.tags.durationMs)
    info.tags.durationMs = Milliseconds(audio->duration, audio->scale);
  auto udta = Boxes(Child(moov, "udta").data);
  Tags(Child(udta, "meta").data, info, artwork);
  Tags(Child(moov, "meta").data, info, artwork);
  info.chapters = NeroChapters(Child(udta, "chpl").data);
  for (auto id : audio->chapterIds) {
    // chpl has a one-byte count; longer books may also include a full text track.
    if (!info.chapters.empty() && info.chapters.size() != 255)
      break;
    for (const auto &t : tracks)
      if (t.id == id) {
        auto chapters = TextChapters(file, t, movieScale);
        if (chapters.size() > info.chapters.size())
          info.chapters = std::move(chapters);
        break;
      }
  }
}
}
