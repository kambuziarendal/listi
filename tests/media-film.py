# SPDX-License-Identifier: MIT
"""Host check: pass a candidate src directory and a new scratch directory."""
from pathlib import Path
import subprocess
import sys

src = Path(__file__).resolve().parents[1] / "src"
candidate, scratch = map(Path, sys.argv[1:])
scratch.mkdir()
subtitle = scratch / "colors.Srt"
subtitle.write_bytes(b"1\n00:00:01,000 --> 00:00:02,000\nHidden\n")
before = subtitle.read_bytes()
# Substitute only the platform API. Compile the actual menu/thumbnail methods.
methods = (src / "MediaFilm.cpp").read_text()
methods = methods[methods.index("namespace Listi {"):]
test = (Path(__file__).with_suffix(".cpp")).read_text()
binary = scratch / "film"
subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                "-I", src, "-I", candidate, "-x", "c++", "-",
                candidate / "Subtitles.cpp", candidate / "TextEncoding.cpp",
                "-o", binary], input=test + "\n" + methods, text=True, check=True)
subprocess.run([binary, scratch], check=True)
assert subtitle.read_bytes() == before
