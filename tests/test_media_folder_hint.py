# SPDX-License-Identifier: MIT
"""Test the same filename-only suggestion code used by the native Files pane."""
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class MediaFolderHints(unittest.TestCase):
    def test_suggestions(self):
        with tempfile.TemporaryDirectory() as temp:
            binary = Path(temp) / "hint-names"
            subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                            "-I", ROOT / "src", ROOT / "tests/media-folder-kind/hint-names.cpp",
                            "-o", binary], check=True)
            subprocess.run([binary], check=True)
