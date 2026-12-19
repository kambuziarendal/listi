#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Decode only the selected local tracks missing from Listi's in-memory cache."""
import json
import math
import os
import subprocess
import sys


# Isolated Python does not add the script's own installation directory.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from listi_audio_format import audio_format


class FingerprinterUnavailable(Exception):
    pass


def extract(path):
    kind = audio_format(path)
    if not kind:
        return None

    try:
        process = subprocess.run(["fpcalc", "-raw", "-json", "-length", "120", path],
                                 stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                 stderr=subprocess.DEVNULL, timeout=90, check=True)
    except FileNotFoundError:
        raise FingerprinterUnavailable(
            "Install Chromaprint (fpcalc) from HaikuDepot to compare recordings.") from None
    except OSError:
        raise FingerprinterUnavailable(
            "Could not start fpcalc. Check your Chromaprint installation.") from None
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
    return {"format": kind, "words": [word & 0xffffffff for word in words], "duration": duration}


def main():
    paths = json.load(sys.stdin)["paths"]
    if not 0 < len(paths) <= 256:
        return 1
    results = []
    for path in paths:
        try:
            value = extract(path)
        except FingerprinterUnavailable as error:
            json.dump({"status": "error", "message": str(error)}, sys.stdout)
            return 1
        except (ValueError, KeyError, TypeError, OSError, subprocess.SubprocessError):
            value = None
        results.append(value or {})
    json.dump(results, sys.stdout, separators=(",", ":"))
    return 0


if __name__ == "__main__":
    sys.exit(main())
