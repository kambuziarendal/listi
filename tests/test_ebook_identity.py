# SPDX-License-Identifier: MIT
"""Probe real, renamed and invalid EPUB packages without starting the renderer."""
import os
from pathlib import Path
import runpy
import shlex
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
FIX = ROOT / "tests/ebook-kind"
fixtures = runpy.run_path(str(FIX / "fixtures.py"))


class EpubIdentity(unittest.TestCase):
    def test_pinned_content(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            probe = root / "probe"
            subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17",
                            *shlex.split(os.environ.get("CPPFLAGS", "")), "-I", ROOT / "src",
                            ROOT / "src/EpubIdentity.cpp", FIX / "probe.cpp", "-ldl", "-o", probe],
                           check=True)
            valid = root / "Harbour.epub"
            fixtures["make_book"](valid)
            renamed = root / "not-reliant-on-a-suffix.bin"
            renamed.write_bytes(valid.read_bytes())
            invalid = root / "invalid"
            invalid.mkdir()
            fixtures["invalid_books"](invalid)
            subprocess.run([probe, "book", valid, renamed], check=True)
            subprocess.run([probe, "other", *sorted(invalid.iterdir())], check=True)
            subprocess.run([probe, "replacement", valid, renamed], check=True)
