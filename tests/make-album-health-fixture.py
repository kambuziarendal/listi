#!/usr/bin/env python3
"""Create two small offline albums to exercise View > Album view on Haiku.

Requires the same host libsndfile as make-album-fixture.py. The covered set
has an internal gap on disc 1, continuous numbering on disc 2, two distinct
known album artists, and one unnumbered track. The uncovered set has varying
track artists, one known album artist and one unknown album artist.
"""
import argparse
from pathlib import Path
import runpy
from tempfile import TemporaryDirectory
from zipfile import ZipFile, ZIP_DEFLATED


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    fixture = runpy.run_path(str(Path(__file__).with_name("make-album-fixture.py")))
    with TemporaryDirectory() as tmp, ZipFile(args.output, "x", ZIP_DEFLATED) as archive:
        seed = Path(tmp) / "seed.flac"
        fixture["make_clip"](fixture["load_sndfile"](), seed, fixture["FLAC_PCM16"],
                             "Seed", "1", "1")
        audio = seed.read_bytes()
        archive.writestr("Covered/cover.png", fixture["make_cover"]())
        for folder, disc, track, artist, album_artist in (
            ("Covered", 1, 1, "Soloist A", "Band A"),
            ("Covered", 1, 3, "Soloist B", "Band B"),
            ("Covered", 2, 1, "Soloist C", "Band A"),
            ("Covered", 2, 2, "Soloist D", "Band A"),
            ("Covered", 1, None, "Soloist E", "Band A"),
            ("Uncovered", 1, 1, "Soloist A", "Band A"),
            ("Uncovered", 1, 2, "Soloist B", None),
        ):
            title = f"D{disc} {track or 'unknown'}"
            tags = {"album": folder, "title": title, "disc": str(disc), "artist": artist}
            if track:
                tags["track"] = str(track)
            if album_artist:
                tags["albumartist"] = album_artist
            archive.writestr(f"{folder}/{title}.flac", fixture["tag_flac"](audio, tags))


if __name__ == "__main__":
    main()
