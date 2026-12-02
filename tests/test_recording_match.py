# SPDX-License-Identifier: MIT
"""Local decoder tests; no network, services or installed media tools needed."""
import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

helper = Path(__file__).resolve().parents[1] / "tools/listi-recording-match.py"
spec = importlib.util.spec_from_file_location("recording_match", helper)
match = importlib.util.module_from_spec(spec)
spec.loader.exec_module(match)


class Fingerprints(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.path = Path(temporary.name) / "Track.flac"
        self.path.write_bytes(b"fLaC fixture")

    def read(self, words):
        reply = json.dumps({"duration": 123.5, "fingerprint": words}).encode()
        with patch.object(match.subprocess, "run", return_value=subprocess.CompletedProcess([], 0, reply)) as run:
            result = match.extract(str(self.path))
        self.assertEqual(run.call_args.args[0], ["fpcalc", "-raw", "-json", "-length", "120", str(self.path)])
        self.assertEqual(self.path.read_bytes(), b"fLaC fixture")
        return result

    def test_signed_and_unsigned_words(self):
        words = list(range(23)) + [-1, 4294967295]
        self.assertEqual(self.read(words), {"duration": 123.5, "words": list(range(23)) + [4294967295] * 2})

    def test_insufficient_or_unusable(self):
        for words in ([], list(range(23)), [0] * 200, list(range(25)) + [2**32], "not raw words"):
            with self.subTest(words=words):
                self.assertIsNone(self.read(words))

    def test_misnamed_identical_copy(self):
        duplicate = self.path.with_suffix(".mp3")
        duplicate.write_bytes(self.path.read_bytes())
        with patch.object(match.subprocess, "run") as run:
            self.assertIsNone(match.extract(str(duplicate)))
            run.assert_not_called()


if __name__ == "__main__":
    unittest.main()
