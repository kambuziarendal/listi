# SPDX-License-Identifier: MIT
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class SubtitleValidation(unittest.TestCase):
    def test_cues_and_filenames(self):
        with tempfile.TemporaryDirectory() as temp:
            program = Path(temp) / "subtitle-validation"
            subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                            "-ffunction-sections", "-Wl,--gc-sections", "-Isrc",
                            "src/SubtitleDownload.cpp", "tests/subtitles/validation.cpp",
                            "-o", program], cwd=ROOT, check=True)
            subprocess.run([program], check=True)


if __name__ == "__main__":
    unittest.main()
