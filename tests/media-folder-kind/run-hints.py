# SPDX-License-Identifier: MIT
"""Start a fresh browser process per phase against a private BFS corpus and settings."""
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile

support = runpy.run_path(str(Path(__file__).with_name("run.py")))
attr, snapshot = support["attr"], support["snapshot"]


def run(binary, repo):
    with tempfile.TemporaryDirectory(prefix="listi-hints-", dir="/boot/home") as tmp:
        root = Path(tmp)
        audio = repo / "tests/media-folder-kind/tone.mp4"
        video = repo / "tests/inspector-video.mp4"
        entries = {
            "Records": [f"{i:02d} Tune.m4a" for i in range(1, 9)],
            "Cinema": ["Harbour.mp4", "Harbour.en.srt", "North.mkv", "North.srt"],
            "Episodes": [f"Coast.S01E{i:02d}.mp4" for i in range(1, 4)] + ["Coast.S01E01.en.srt"],
            "Unmatched": ["North.mp4", "Something else.srt"],
            "Mixed": ["North.mp4", "North.srt", "01 Tune.m4a"],
            "Camera": ["IMG_1010.mp4", "IMG_1010.srt"],
            "Project": ["Kitchen take 1.mp4", "Kitchen take 1.srt"],
            "Ordinary": ["Walk.mp4"],
        }
        media = []
        for name, leaves in entries.items():
            folder = root / name
            folder.mkdir()
            for leaf in leaves:
                path = folder / leaf
                if path.suffix == ".srt":
                    path.write_text("1\n00:00:00,000 --> 00:00:00,100\nHello.\n")
                else:
                    shutil.copyfile(audio if path.suffix == ".m4a" else video, path)
                subprocess.run(["addattr", "Fixture:Keep", leaf, path], check=True)
                media.append(path)
        before = snapshot(media)
        expected = {name: None for name in entries}

        def phase(name, action, kind=None):
            subprocess.run([binary, root, name, action], cwd=repo, check=True, timeout=90)
            if kind:
                expected[name] = kind.encode() + b"\0"
            assert {n: attr(root / n) for n in entries} == expected, (name, action)
            assert snapshot(media) == before, (name, action, "media or sidecar changed")

        phase("Records", "dismiss")
        phase("Records", "dismissed")
        phase("Episodes", "disable")
        phase("Cinema", "disabled")
        phase("Cinema", "enable")
        phase("Cinema", "Movies", "Movies")
        phase("Cinema", "reopenMovies")
        phase("Episodes", "Series", "Series")
        phase("Episodes", "reopenSeries")
        phase("Unmatched", "reject")
        phase("Mixed", "reject")
        phase("Camera", "quiet")
        phase("Project", "quiet")
        phase("Ordinary", "Video", "Video")
        print("PASS fresh Files suggestions, explicit tags only, media and sidecar readback", flush=True)
