#!/usr/bin/env python3
"""Generate the playable ZIP fixture consumed by tests/album-ui.py.

Run on a host with Python 3 and libsndfile 1.2+ built with FLAC and MP3 encoding
support (for example, Debian's libsndfile1). The guest only needs the output ZIP
and Python. The clips share the 2024 album Bølgeblikk and have disc tags
for two groups. A generated geometric PNG serves as the sidecar cover.
Usage: python3 tests/make-album-fixture.py /tmp/album-fixture.zip
"""
import argparse
import ctypes as c
from ctypes.util import find_library
import hashlib
import json
import math
from pathlib import Path
import struct
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZipFile
import zlib


SAMPLE_RATE = 32000
FRAMES = SAMPLE_RATE * 20
FLAC_PCM16 = 0x170002
MP3_LAYER_III = 0x230082
CLIPS = (
    ("Zulu Åsen.flac", FLAC_PCM16, "Første spor", "1", "1"),
    ("Maskert mellomsang.mp3", MP3_LAYER_III, "Andre spor", "2", "1"),
    ("Alpha Blå kveld.mp3", MP3_LAYER_III, "Tredje spor", "3", "2"),
)
STRING_FIELDS = {"title": 1, "artist": 4, "date": 6, "album": 7, "track": 9}


class SoundInfo(c.Structure):
    _fields_ = [
        ("frames", c.c_int64), ("samplerate", c.c_int), ("channels", c.c_int),
        ("format", c.c_int), ("sections", c.c_int), ("seekable", c.c_int),
    ]


def load_sndfile():
    library = find_library("sndfile")
    if not library:
        raise RuntimeError("Install libsndfile with FLAC and MP3 encoding support")
    snd = c.CDLL(library)
    snd.sf_open.argtypes = [c.c_char_p, c.c_int, c.POINTER(SoundInfo)]
    snd.sf_open.restype = c.c_void_p
    snd.sf_close.argtypes = [c.c_void_p]
    snd.sf_close.restype = c.c_int
    snd.sf_write_short.argtypes = [c.c_void_p, c.POINTER(c.c_short), c.c_int64]
    snd.sf_write_short.restype = c.c_int64
    snd.sf_read_short.argtypes = snd.sf_write_short.argtypes
    snd.sf_read_short.restype = c.c_int64
    snd.sf_get_string.argtypes = [c.c_void_p, c.c_int]
    snd.sf_get_string.restype = c.c_char_p
    return snd


def tag_flac(raw, tags):
    def sized(data):
        return len(data).to_bytes(4, "little") + data

    offset = 4
    while offset + 4 <= len(raw):
        block_type = raw[offset]
        size = int.from_bytes(raw[offset + 1:offset + 4], "big")
        if block_type & 127 == 4:
            field_names = {"track": "tracknumber", "disc": "discnumber"}
            fields = {field_names.get(key, key): value for key, value in tags.items()}
            comments = b"".join(sized(f"{key}={value}".encode("utf-8"))
                                for key, value in fields.items())
            payload = sized(b"fixture") + len(fields).to_bytes(4, "little") + comments
            return (raw[:offset + 1] + len(payload).to_bytes(3, "big") + payload
                    + raw[offset + 4 + size:])
        if block_type & 128:
            break
        offset += 4 + size
    raise RuntimeError("FLAC encoder did not produce a Vorbis comment block")


def tag_mp3(raw, tags):
    if raw.startswith(b"ID3"):
        size = 0
        for byte in raw[6:10]:
            size = size * 128 + byte
        raw = raw[10 + size:]
    frames = []
    for key, name in (("title", b"TIT2"), ("artist", b"TPE1"),
                      ("album", b"TALB"), ("track", b"TRCK"),
                      ("disc", b"TPOS"), ("date", b"TYER")):
        payload = b"\x01" + tags[key].encode("utf-16")
        frames.append(name + len(payload).to_bytes(4, "big") + b"\x00\x00" + payload)
    body = b"".join(frames)
    size = bytes((len(body) >> shift) & 127 for shift in (21, 14, 7, 0))
    return b"ID3\x03\x00\x00" + size + body + raw


def decode_clip(snd, path, tags):
    info = SoundInfo()
    handle = snd.sf_open(bytes(path), 0x10, c.byref(info))  # SFM_READ
    if not handle:
        raise RuntimeError(f"Could not reopen encoded clip: {path.name}")
    samples = (c.c_short * 1000)()
    try:
        fields = {key: (snd.sf_get_string(handle, index) or b"").decode("utf-8")
                  for key, index in STRING_FIELDS.items()}
        if (info.samplerate != SAMPLE_RATE or info.frames < FRAMES
                or snd.sf_read_short(handle, samples, len(samples)) != len(samples)
                or max(samples) < 1000):
            raise RuntimeError(f"Decoded clip is not intact: {path.name}")
        # Some libsndfile builds do not expose all track and date tags.
        if (any(fields[key] != tags[key] for key in ("title", "artist", "album"))
                or any(fields[key] not in ("", tags[key]) for key in ("track", "date"))):
            raise RuntimeError(f"Decoded tags do not match: {path.name}: {fields!r}")
        return info, fields
    finally:
        snd.sf_close(handle)


def make_clip(snd, path, encoding, title, track, disc):
    info = SoundInfo(samplerate=SAMPLE_RATE, channels=1, format=encoding)
    handle = snd.sf_open(bytes(path), 0x20, c.byref(info))  # SFM_WRITE
    if not handle:
        raise RuntimeError(f"libsndfile cannot encode {path.suffix} audio")
    frequency = .04 + .025 * int(track)
    samples = (c.c_short * FRAMES)(*(int(10000 * math.sin(i * frequency)) for i in range(FRAMES)))
    try:
        written = snd.sf_write_short(handle, samples, FRAMES)
    finally:
        status = snd.sf_close(handle)
    if written != FRAMES or status != 0:
        raise RuntimeError(f"Could not write complete audio: {path.name}")

    tags = {"title": title, "artist": "Kambuzi QA", "album": "Bølgeblikk", "track": track,
            "disc": disc, "date": "2024"}
    insert_tags = tag_flac if encoding == FLAC_PCM16 else tag_mp3
    raw = insert_tags(path.read_bytes(), tags)
    path.write_bytes(raw)
    info, fields = decode_clip(snd, path, tags)
    return {"name": path.name, "tags": tags, "independent_read": fields, "frames": info.frames,
            "sample_rate": info.samplerate, "bytes": len(raw), "sha256": hashlib.sha256(raw).hexdigest()}


def make_cover():
    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data
                + struct.pack(">I", zlib.crc32(kind + data)))

    size = 96
    pixels = bytearray()
    for y in range(size):
        pixels.append(0)  # PNG row filter: none
        for x in range(size):
            distance_squared = (x - 47) ** 2 + (y - 47) ** 2
            if 18 ** 2 <= distance_squared <= 33 ** 2:
                color = (239, 132, 71)
            elif y > 54 + (x % 24) // 2:
                color = (61, 174, 167)
            else:
                color = (22, 42, 73)
            pixels.extend(color)

    header = struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
            + chunk(b"IDAT", zlib.compress(pixels)) + chunk(b"IEND", b""))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new ZIP file to create")
    args = parser.parse_args()
    snd = load_sndfile()
    with TemporaryDirectory(prefix="listi-album-fixture-") as folder:
        root = Path(folder)
        tracks = [make_clip(snd, root / name, encoding, title, track, disc)
                  for name, encoding, title, track, disc in CLIPS]
        cover = make_cover()
        manifest = {"tracks": tracks, "cover": {"name": "cover.png", "bytes": len(cover),
                                                 "sha256": hashlib.sha256(cover).hexdigest()}}
        with ZipFile(args.output, "x", ZIP_DEFLATED) as archive:
            archive.writestr("album/cover.png", cover)
            archive.writestr("fixture-oracle.json",
                             json.dumps(manifest, ensure_ascii=False, indent=2) + "\n")
            for name, *_ in CLIPS:
                archive.write(root / name, f"album/{name}")
    print(f"Created {args.output} with three independently decoded clips")


if __name__ == "__main__":
    main()
