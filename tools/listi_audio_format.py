# SPDX-License-Identifier: MIT
"""Identify local inputs to fpcalc; a filename alone does not establish a format."""
import os
import stat


def _format(stream, suffix):
    header = stream.read(12)
    if suffix == ".flac" and header.startswith(b"fLaC"):
        return "FLAC"
    if suffix == ".wav" and header.startswith(b"RIFF") and header[8:12] == b"WAVE":
        return "WAV"
    if suffix == ".m4a" and header[4:8] == b"ftyp":
        return "M4A"
    if suffix in (".ogg", ".oga", ".opus") and header.startswith(b"OggS\x00\x02"):
        # The identification packet starts after the first page's lacing table.
        stream.seek(26)
        count = stream.read(1)
        if not count or not count[0]:
            return None
        segments = stream.read(count[0])
        if len(segments) != count[0] or segments[0] < 7:
            return None
        ident = stream.read(8)
        if ident == b"OpusHead":
            return "Opus"
        if suffix != ".opus" and ident.startswith(b"\x01vorbis"):
            return "Vorbis"
        return None
    if suffix not in (".aac", ".mp3"):
        return None
    if header.startswith(b"ID3"):
        if len(header) < 10 or header[3] not in (2, 3, 4) or any(b & 128 for b in header[6:10]):
            return None
        size = 0
        for b in header[6:10]:
            size = (size << 7) | b
        footer = 10 if header[3] == 4 and header[5] & 16 else 0
        stream.seek(10 + size + footer)
        header = stream.read(4)
    if len(header) < 4 or header[0] != 255 or header[1] & 224 != 224:
        return None
    if suffix == ".aac" and header[1] & 6 == 0 and (header[2] >> 2) & 15 < 13:
        return "AAC"
    if suffix == ".mp3" and header[1] & 6 == 2 and header[1] & 24 != 8:
        return "MP3"
    return None


def audio_format(path):
    if not os.path.isabs(path):
        return None
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    with os.fdopen(fd, "rb") as stream:
        if stat.S_ISREG(os.fstat(fd).st_mode):
            return _format(stream, os.path.splitext(path)[1].lower())
    return None
