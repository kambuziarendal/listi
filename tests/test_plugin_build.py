# SPDX-License-Identifier: MIT
"""Exercise the real loader with synthetic API 1 images and ordered search roots."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT / "tests/plugin-build"


@unittest.skipUnless(sys.platform.startswith("linux"), "Linux image adapter")
class PluginBuild(unittest.TestCase):
    def test_first_image_must_match(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            compiler = ["c++", "-std=c++17", "-I", ROOT / "src", "-I", ROOT / "include/listi"]
            for header in ("image.h", "Path.h", "FindDirectory.h"):
                (root / header).touch()
            subprocess.run([*compiler, "-I", root, FIXTURE / "loader.cpp", "-ldl", "-pthread",
                            "-o", root / "loader"], check=True)
            dirs = [root / name for name in ("unstamped", "old", "different", "current")]
            for mode, directory in enumerate(dirs):
                (directory / "Listi").mkdir(parents=True)
                for slot, addon in enumerate(("archive_extra", "inspect", "media", "tools", "net")):
                    name = "listi_" + addon
                    subprocess.run([*compiler, "-shared", "-fPIC", "-fvisibility=hidden",
                                    f"-DMODE={mode}", f"-DSLOT={slot}", f'-DROLE="{name}"',
                                    FIXTURE / "addon.cpp", "-o", directory / "Listi" / name], check=True)
            subprocess.run([root / "loader", *dirs], check=True)
