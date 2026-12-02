# SPDX-License-Identifier: MIT
"""Local decoder tests; no network, services or installed media tools needed."""
import array
import hashlib
import importlib.util
import math
import shutil
import wave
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
        self.assertEqual(self.read(words), {"format": "FLAC", "duration": 123.5, "words": list(range(23)) + [4294967295] * 2})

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


    def test_ogg_alias_and_codec(self):
        def ogg(packet):
            return b"OggS\x00\x02" + bytes(20) + bytes((1, len(packet))) + packet
        for name, packet, expected in (
            ("song.ogg", b"\x01vorbis", "Vorbis"), ("song.OGA", b"\x01vorbis", "Vorbis"),
            ("song.ogg", b"OpusHead", "Opus"), ("song.opus", b"OpusHead", "Opus"),
            ("movie.ogg", b"\x80theora", None), ("song.opus", b"\x01vorbis", None),
        ):
            with self.subTest(name=name, packet=packet):
                track = self.path.with_name(name)
                track.write_bytes(ogg(packet))
                self.assertEqual(match.audio_format(str(track)), expected)

    @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("fpcalc"),
                         "real encoders and local Chromaprint required")
    def test_real_encoded_files(self):
        source = self.path.with_suffix(".wav")
        rate = 22050
        with wave.open(str(source), "wb") as wav:
            wav.setparams((1, 2, rate, 0, "NONE", "not compressed"))
            for i in range(48):
                note = 220 * 2 ** (((i * 13 + i // 3) % 19) / 12)
                pcm = array.array("h", (int(15000 * math.sin(2 * math.pi * note * t / rate))
                                         for t in range(rate // 2)))
                wav.writeframesraw(pcm.tobytes())
        def read(path, expected):
            before = hashlib.sha256(path.read_bytes()).digest()
            fp = match.extract(str(path))
            self.assertIsNotNone(fp)
            self.assertEqual(fp["format"], expected)
            self.assertEqual(before, hashlib.sha256(path.read_bytes()).digest())
            return fp["words"]
        original = read(source, "WAV")
        for extension, codec, kind in (("flac", "flac", "FLAC"), ("mp3", "libmp3lame", "MP3"),
                                       ("ogg", "libvorbis", "Vorbis"), ("opus", "libopus", "Opus"),
                                       ("m4a", "aac", "M4A"), ("aac", "aac", "AAC")):
            with self.subTest(kind=kind):
                path = source.with_suffix("." + extension)
                subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", str(source),
                                "-c:a", codec, str(path)], check=True)
                words = read(path, kind)
                count = min(len(original), len(words))
                # Unlike compressed file hashes, these should be close even after encoding.
                errors = sum(bin(a ^ b).count("1") for a, b in zip(original, words))
                self.assertLess(errors / (32 * count), 0.08)


if __name__ == "__main__":
    unittest.main()
