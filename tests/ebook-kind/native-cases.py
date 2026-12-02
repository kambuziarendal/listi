# SPDX-License-Identifier: MIT
"""Independent read-back of ebook and spoken-book labels after each fresh opening."""
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile

fixtures = runpy.run_path(str(Path(__file__).with_name("fixtures.py")))
support = runpy.run_path(str(Path(__file__).parents[1] / "media-folder-kind/run.py"))
attr, snapshot = support["attr"], support["snapshot"]


def run(binary, repo):
    title = fixtures["TITLE"]
    with tempfile.TemporaryDirectory(prefix="listi-ebook-kind-", dir="/boot/home") as tmp:
        root = Path(tmp)
        ebooks, spoken, mixed, invalid = [root / name for name in ("Reading", "Listening", "Mixed", "Invalid")]
        for folder in (ebooks, spoken, mixed, invalid):
            folder.mkdir()
        book, audio = ebooks / (title + ".epub"), spoken / (title + ".m4b")
        fixtures["make_book"](book)
        shutil.copyfile(repo / "tests/media-folder-kind/tone.mp4", audio)
        shutil.copyfile(book, mixed / book.name)
        shutil.copyfile(audio, mixed / audio.name)
        fixtures["invalid_books"](invalid)
        files = [p for folder in (ebooks, spoken, mixed, invalid) for p in folder.iterdir()]
        for p in files:
            subprocess.run(["addattr", "Fixture:Keep", p.name, p], check=True)
        before = snapshot(files)
        expected = {folder: None for folder in (ebooks, spoken, mixed, invalid)}

        def phase(folder, action, initial="None", result=None):
            subprocess.run([binary, folder, "book-" + action, initial], cwd=repo, check=True, timeout=90)
            if result is not None:
                expected[folder] = result
            assert {d: attr(d) for d in expected} == expected, (action, "folder label read-back")
            assert snapshot(files) == before, (action, "file bytes, metadata or attributes changed")

        phase(ebooks, "choose", result=b"Ebook\0")
        phase(spoken, "choose", result=b"Audiobook\0")
        phase(ebooks, "open", "Ebook")
        phase(spoken, "open", "Audiobook")
        phase(ebooks, "replaced", "Ebook")
        phase(mixed, "reject")
        phase(invalid, "reject")
        # With several titles, opening a folder must not silently choose a book.
        another = ebooks / "A different title.epub"
        fixtures["make_book"](another, "A different title")
        files.append(another)
        before.update(snapshot([another]))
        phase(ebooks, "select", "Ebook")
        print("PASS identical title, fresh ebook Inspector and audio-library routes, catattr read-back", flush=True)
