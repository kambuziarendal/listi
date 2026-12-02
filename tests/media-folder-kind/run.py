# SPDX-License-Identifier: MIT
"""Independent Haiku UI oracle: separate process for each fresh opening."""
from pathlib import Path
import hashlib
import shutil
import subprocess
import tempfile

ATTRIBUTE = "Listi:MediaFolderKind"


def attr(path, name=ATTRIBUTE):
    result = subprocess.run(["catattr", "-r", name, path], capture_output=True)
    return result.stdout if result.returncode == 0 else None


def snapshot(media):
    result = {}
    for path in media:
        st = path.stat()
        result[path] = (st.st_dev, st.st_ino, st.st_mtime_ns, st.st_size,
                        hashlib.sha256(path.read_bytes()).digest(),
                        subprocess.check_output(["listattr", "-l", path]),
                        attr(path, "Fixture:Keep"))
    return result


def run(binary, repo):
    with tempfile.TemporaryDirectory(prefix="listi-media-kind-", dir="/boot/home") as tmp:
        root = Path(tmp)
        audio, video, mixed = (root / name for name in ("audio", "video", "mixed"))
        for folder in (audio, video, mixed):
            folder.mkdir()
        for dest in (audio, mixed):
            shutil.copyfile(repo / "tests/media-folder-kind/tone.mp4", dest / "voice.mp4")
        for dest in (video, mixed):
            shutil.copyfile(repo / "tests/inspector-video.mp4", dest / "movie.mp3")
        media = [p for d in (audio, video, mixed) for p in d.iterdir()]
        for p in media:
            subprocess.run(["addattr", "Fixture:Keep", p.name, p], check=True)
        original = snapshot(media)

        def phase(folder, before, action, expected):
            assert attr(folder) == before
            previous = ("Unrecognized" if action == "foreign" else
                        before[:-1].decode() if before is not None else "None")
            subprocess.run([binary, folder, action, previous], cwd=repo, check=True, timeout=90)
            assert attr(folder) == expected, (folder, action, attr(folder))
            assert snapshot(media) == original, "a media file changed during folder labeling"

        phase(audio, None, "inspect", None)
        phase(audio, None, "Music", b"Music\0")
        phase(audio, b"Music\0", "Podcast", b"Podcast\0")
        phase(audio, b"Podcast\0", "Audiobook", b"Audiobook\0")
        phase(audio, b"Audiobook\0", "Music", b"Music\0")  # replacement must truncate
        phase(audio, b"Music\0", "remove", None)
        phase(video, None, "Video", b"Video\0")
        phase(mixed, None, "mixed", None)
        subprocess.run(["addattr", "-t", "int32", ATTRIBUTE, "77", audio], check=True)
        foreign = attr(audio)
        assert foreign is not None and len(foreign) == 4
        phase(audio, foreign, "foreign", foreign)
        subprocess.run([binary, root, "stale"], cwd=repo, check=True, timeout=90)
        assert snapshot(media) == original
        print("PASS fresh Files windows, catattr bytes, media contents and attributes", flush=True)
