#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Decode only the selected local tracks missing from Listi's in-memory cache."""
import json
import math
import os
import stat
import subprocess
import sys


def extract(path):
    if not os.path.isabs(path) or not stat.S_ISREG(os.lstat(path).st_mode):
        return None
    # Do not classify the same file bytes as two different formats just because
    # someone gave a copy a different suffix.
    with open(path, "rb") as stream:
        header = stream.read(4)
    extension = os.path.splitext(path)[1].lower()
    if extension == ".flac":
        if header != b"fLaC":
            return None
    elif extension == ".mp3":
        if not (header.startswith(b"ID3") or
                (len(header) >= 2 and header[0] == 255 and header[1] & 224 == 224)):
            return None
    else:
        return None

    process = subprocess.run(["fpcalc", "-raw", "-json", "-length", "120", path],
                             stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                             stderr=subprocess.DEVNULL, timeout=90, check=True)
    data = json.loads(process.stdout)
    words = data["fingerprint"]
    duration = float(data["duration"])
    if not (math.isfinite(duration) and duration > 0 and isinstance(words, list)
            and 24 <= len(words) <= 1024
            and all(type(word) is int and -(2**31) <= word < 2**32 for word in words)):
        return None
    # Silence and short repeating tones do not carry reliable matching evidence.
    if len(set(words)) < 8:
        return None
    return {"words": [word & 0xffffffff for word in words], "duration": duration}


def main():
    paths = json.load(sys.stdin)["paths"]
    if not 0 < len(paths) <= 256:
        return 1
    results = []
    for path in paths:
        try:
            value = extract(path)
        except (ValueError, KeyError, TypeError, OSError, subprocess.SubprocessError):
            value = None
        results.append(value or {})
    json.dump(results, sys.stdout, separators=(",", ":"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
