# SPDX-License-Identifier: MIT
"""Portable Film visibility test with real subtitle lookup, not a decoder test."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class FilmVisibility(unittest.TestCase):
    def test_visibility_and_subtitles(self):
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / "film-visibility"
            folder = Path(temp) / "movies"
            folder.mkdir()
            (folder / "colors.mkv").touch()
            (folder / "colors.Srt").write_text(
                "1\n00:00:01,000 --> 00:00:02,000\nRød, grønn, blå\n", encoding="utf-8")
            before = {p.name: p.read_bytes() for p in folder.iterdir()}
            subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                            "-I", ROOT / "src", ROOT / "tests/media-folder-kind/film-visibility.cpp",
                            ROOT / "src/Subtitles.cpp", ROOT / "src/TextEncoding.cpp",
                            "-o", binary], check=True)
            subprocess.run([binary, folder], check=True)
            self.assertEqual(before, {p.name: p.read_bytes() for p in folder.iterdir()})
