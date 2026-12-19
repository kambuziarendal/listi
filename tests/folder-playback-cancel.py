# SPDX-License-Identifier: MIT
"""Host regression: pass a new scratch directory, optionally a saved src snapshot."""
import subprocess
import sys
from pathlib import Path

here = Path(__file__).resolve().parent
src = here.parent / "src"
candidate = Path(sys.argv[2]) if len(sys.argv) > 2 else src
scratch = Path(sys.argv[1])
scratch.mkdir()
code = Path(__file__).with_suffix(".cpp").read_text()
for name in ("FolderMedia.h", "FolderMedia.cpp", "FolderPlaybackSession.h"):
    unit = (candidate / name).read_text()
    code += "\n" + unit[unit.index("namespace Listi {"):]
program = scratch / "cancel"
subprocess.run(["c++", "-std=c++17", "-Wno-multichar", "-Wall", "-Wextra", "-Werror",
                "-pthread", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                "-no-pie", "-I", src, "-x", "c++", "-", "-o", program],
               input=code + "\nint main() { return exercise<Listi::FolderPlaybackSession>(); }",
               text=True, check=True)
subprocess.run([program], check=True, timeout=15)
