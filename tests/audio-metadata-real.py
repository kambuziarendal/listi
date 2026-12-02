#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build the portable metadata reader; encode and inspect small real audio tracks.

Usage: python3 tests/audio-metadata-real.py [--ffmpeg /path/to/ffmpeg]
Requires FFmpeg with AAC, MP3, Vorbis and Opus encoders, and a C++17 compiler.
No downloads, writes to media libraries, or network service.
"""
import argparse
import base64
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ffmpeg", default="ffmpeg")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="listi-metadata-") as tmp:
        folder = Path(tmp)
        probe = folder / "probe"
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-O2",
                        "-I", ROOT / "src", ROOT / "tests/audio-metadata-probe.cpp",
                        ROOT / "src/MusicTags.cpp", *sorted((ROOT / "src").glob("AudioMetadata*.cpp")),
                        "-o", probe], check=True)

        def run(*argv):
            subprocess.run([args.ffmpeg, "-v", "error", "-nostdin", *argv], check=True)

        def read(path):
            stat = path.stat()
            original = hashlib.sha256(path.read_bytes()).digest()
            output = subprocess.check_output([probe, path], text=True)
            assert original == hashlib.sha256(path.read_bytes()).digest()
            assert path.stat().st_mtime_ns == stat.st_mtime_ns
            return output.splitlines()

        def expect(path, *entries):
            lines = read(path)
            for value in entries:
                assert value in lines, (path.name, value, lines)
            print("PASS", path.name, *entries)

        wave = folder / "source.wav"
        run("-f", "lavfi", "-i", "sine=d=2", "-c:a", "pcm_s16le", wave)
        meta = folder / "chapters.ffmeta"
        meta.write_text(";FFMETADATA1\n"
                        "[CHAPTER]\nTIMEBASE=1/1000\nSTART=0\nEND=1050\ntitle=Åpning\n"
                        "[CHAPTER]\nTIMEBASE=1/1000\nSTART=1050\nEND=2000\ntitle=Avslutning\n",
                        encoding="utf-8")
        tags = ["-metadata", "title=Song", "-metadata", "artist=Per",
                "-metadata", "album=Album", "-metadata", "track=3", "-metadata", "date=2026-04-03"]
        for ext, codec, label in (("oga", "libvorbis", "Ogg Vorbis"), ("opus", "libopus", "Ogg Opus"),
                                  ("m4a", "aac", "MPEG-4 audio"), ("wav", "pcm_s16le", "WAV"),
                                  ("flac", "flac", "FLAC"), ("mp3", "libmp3lame", "MP3")):
            path = folder / ("song." + ext)
            run("-i", wave, "-c:a", codec, *tags, path)
            expect(path, "valid=1", "format=" + label, "artist=Per", "name=Song", "album=Album",
                   "track=3", "date=2026-04-03")

        for name, options in (("dual", []), ("chapter-track", ["-movflags", "disable_chpl"])):
            book = folder / (name + ".m4b")
            run("-i", wave, "-i", meta, "-map", "0:a", "-map_chapters", "1", "-c:a", "aac",
                *tags, *options, book)
            if options:
                assert b"chpl" not in book.read_bytes(), "test must exercise the referenced text track alone"
            expect(book, "valid=1", "author=Per", "chapter=0:Åpning", "chapter=1050:Avslutning")

        chaptered = folder / "single-file.mp3"
        run("-i", wave, "-i", meta, "-map", "0:a", "-map_chapters", "1",
            "-c:a", "libmp3lame", *tags, "-metadata", "author=Liv", chaptered)
        expect(chaptered, "valid=1", "author=Liv", "chapter=0:Åpning", "chapter=1050:Avslutning")
        chaptered = folder / "single-file.flac"
        run("-i", wave, "-c:a", "flac", "-metadata", "CHAPTER001=00:00:00.000",
            "-metadata", "CHAPTER001NAME=Åpning", "-metadata", "CHAPTER002=00:00:01.050",
            "-metadata", "CHAPTER002NAME=Avslutning", chaptered)
        expect(chaptered, "valid=1", "chapter=0:Åpning", "chapter=1050:Avslutning")

        # Date + distinct show/author fields, including comments spanning multiple Ogg pages.
        podcast = folder / "episode.ogg"
        image = base64.b64decode("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8"
                                 "/x8AAwMCAO+a1XkAAAAASUVORK5CYII=")
        picture = (struct.pack(">II", 3, 9) + b"image/png" + struct.pack(">6I", 0, 1, 1, 24, 0, len(image)) + image)
        run("-i", wave, "-c:a", "libopus", *tags, "-metadata", "show=Blue series",
            "-metadata", "author=Ann", "-metadata", "comment="+"z"*66000, "-metadata",
            "METADATA_BLOCK_PICTURE=" + base64.b64encode(picture).decode(), podcast)
        expect(podcast, "valid=1", "format=Ogg Opus", "show=Blue series", "author=Ann",
               "date=2026-04-03", f"cover={len(image)}")

        raw = folder / "raw.aac"
        run("-i", wave, "-c:a", "aac", "-f", "adts", raw)
        expect(raw, "valid=1", "format=AAC", "album=", "date=")
        bad = folder / "not-audio.ogg"
        bad.write_bytes(b"not an ogg audio stream")
        expect(bad, "valid=0")
        link = folder / "linked.oga"
        link.symlink_to(podcast)
        expect(link, "valid=0")


if __name__ == "__main__":
    main()
