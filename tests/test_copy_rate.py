"""Deterministic active-clock/byte regression for the local transfer graph."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile
import unittest


class CopyRateTest(unittest.TestCase):
    def test_measured_intervals(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as work:
            binary = Path(work) / "copy-rate"
            subprocess.run([*shlex.split(os.environ.get("CXX", "c++")), "-std=c++17",
                            "-Wall", "-Wextra", "-Werror", "-I", root / "src",
                            root / "tests/rate/copy-rate.cpp", "-o", binary], check=True)
            subprocess.run([binary], check=True)


if __name__ == "__main__":
    unittest.main()
