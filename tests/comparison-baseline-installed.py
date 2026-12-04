#!/usr/bin/env python3
"""Exercise the installed app on a private Haiku desktop with no saved baseline."""
from contextlib import contextmanager
import hashlib
import os
from pathlib import Path
from runpy import run_path
import subprocess
import tempfile

ui = run_path(str(Path(__file__).with_name("project-copies-installed.py")))
support, hey, wait = (ui[key] for key in ("support", "hey", "wait"))
legacy_store = Path("/boot/home/config/settings/Listi_compare_baseline")


def pair_stores():
    return set(legacy_store.parent.glob(f"{legacy_store.name}_*"))


@contextmanager
def compare_window(left, right):
    process = subprocess.Popen([support["APP"], "--new-window", left])
    try:
        wait(lambda: str(left) in support["windows"]().values(), "main window")
        window = next(i for i, path in support["windows"]().items() if path == str(left))
        hey("set", "DestinationPath", "of", "Window", window, "to", right)
        wait(lambda: hey("get", "DestinationPath", "of", "Window", window) == str(right)
             and hey("get", "PathReady", "of", "Window", window) == "true", "both folders ready")
        bar = ("of", "MenuBar", "of", "Window", window)
        view = next(i for i in range(int(hey("count", "MenuItem", *bar)))
                    if hey("get", "Label", "of", "MenuItem", i, *bar) == "View")
        ui["menu"](window, "Compare folders...", view)
        wait(lambda: hey("get", "Enabled", "of", "View", "compare by hash", *ui["dialog"]) == "true",
             "View > Compare folders...")
        yield
    finally:
        if process.poll() is None:
            hey("quit")
            process.wait(timeout=15)


def compare(expected):
    ui["click"]("compare by hash")
    ui["receipt"](expected)
    print(ui["text"]("compare summary"), flush=True)


def snapshot(*folders):
    return {p: (p.stat().st_dev, p.stat().st_ino, p.stat().st_mtime_ns, p.read_bytes())
            for folder in folders for p in folder.iterdir()}


def check(root):
    left = root / "Left"
    right = root / "Right"
    original = b"base"
    for folder in (left, right):
        folder.mkdir()
        for name in ("conflict.txt", "from-left", "left-extra", "from-right",
                     "converged", "unchanged", "missing-left"):
            (folder / name).write_bytes(original)
    # Do not mistake an existing difference for a later edit.
    (right / "unchanged").write_bytes(b"already different and longer")
    (right / "missing-left").write_bytes(b"physical right baseline")
    before = snapshot(left, right)
    stores_before = pair_stores()
    with compare_window(left, right):
        compare("Earlier changes are unknown")
        ui["click"]("save comparison baseline")
        ui["receipt"]("Saved the baseline for this folder pair")
    store, = pair_stores() - stores_before
    saved = store.read_bytes()
    assert snapshot(left, right) == before
    try:
        for path, data in [(left / "conflict.txt", b"LEFT"), (right / "conflict.txt", b"RGHT"),
                           (left / "from-left", b"a longer revision"), (right / "from-right", b"next"),
                           (left / "left-extra", b"updated"),
                           (left / "converged", b"same"), (right / "converged", b"same")]:
            path.write_bytes(data)
            os.utime(path, ns=(before[path][2], before[path][2]))
        for folder in (left, right):
            (folder / "new-pair").write_bytes(b"new")
        (left / "missing-left").unlink()
        expected = snapshot(left, right)
        with compare_window(left, right):
            compare("two-sided conflicts: 1; 2 left only, 1 right only, 1 converged, 1 unchanged, 1 without paired hashes")
            assert "1 on left, 0 on right" in ui["text"]("compare summary")
            assert hey("get", "Enabled", "of", "View", "confirm compared copy", *ui["dialog"]) == "false"
        assert snapshot(left, right) == expected
        with compare_window(right, left):
            compare("two-sided conflicts: 1; 1 left only, 2 right only, 1 converged, 1 unchanged, 1 without paired hashes")
            assert "0 on left, 1 on right" in ui["text"]("compare summary")
        assert snapshot(left, right) == expected
        right.rename(root / "Previous right")
        right.mkdir()
        (right / "conflict.txt").write_bytes(b"different folder with same name")
        with compare_window(left, right):
            compare("Earlier changes are unknown")
        assert (right / "conflict.txt").read_bytes() == b"different folder with same name"
        for path in (left / "conflict.txt", root / "Previous right" / "conflict.txt"):
            st = path.stat()
            print(path, f"{st.st_dev}:{st.st_ino}", hashlib.sha256(path.read_bytes()).hexdigest(), flush=True)
        print("PASS: verified independent content histories after restart and unchanged file identities, bytes and mtimes.")
    finally:
        if store.read_bytes() != saved:
            raise RuntimeError("Saved baseline changed unexpectedly; not removing it.")
        store.unlink()


if __name__ == "__main__":
    if legacy_store.exists() or legacy_store.is_symlink():
        raise SystemExit("Refusing to disturb an existing baseline.")
    if subprocess.run(["hey", "-o", support["SIGNATURE"], "count", "Window"],
                      capture_output=True).returncode == 0:
        raise SystemExit("Close existing Listi windows before this test.")
    with tempfile.TemporaryDirectory(prefix="listi-baseline-", dir="/boot/home") as scratch:
        check(Path(scratch))
