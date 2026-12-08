#!/usr/bin/env python3
"""Verify a saved recipe in the installed Listi UI, using private BFS fixtures."""
from contextlib import contextmanager
import hashlib
from pathlib import Path
from runpy import run_path
import subprocess
import tempfile

support = run_path(str(Path(__file__).with_name("multiwindow-installed.py")))
hey, menu, wait = (support[key] for key in ("hey", "menu", "wait_for"))
dialog = ("of", "Window", "Listi: Bulk rename")
pane = ("of", "Window", 0)
store = Path("/boot/home/config/settings/Listi_rename_recipe")


def click(control):
    hey("let", "View", control, *dialog, "do", "_KYD", "with", "bytes= ")


def text(control):
    return hey("get", "Text", "of", "View", control, *dialog)


def field(control, value):
    hey("set", "Value", "of", "View", control, *dialog, "to", value)


def enabled(control):
    return hey("get", "Enabled", "of", "View", control, *dialog) == "true"


def snapshot(folder):
    return {path.name: (path.stat().st_ino, path.read_bytes()) for path in folder.iterdir()}


def open_batch(files):
    menu(0, "All", "Select")
    count = int(hey("count", "SourceSelection", *pane))
    assert {hey("get", "SourceSelection", i, *pane) for i in range(count)} == {
        str(path) for path in files
    }
    menu(0, "Bulk rename...", "Files and folders", "Files")
    wait(lambda: text("rename status") == "0 name changes", "ordinary Bulk rename window")


def close_batch():
    click("close-rename")
    wait(lambda: hey("count", "Window") == "1", "Close dismisses the rename window")


@contextmanager
def browser(folder):
    process = subprocess.Popen([support["APP"], "--new-window", folder])
    try:
        wait(lambda: hey("get", "SourcePath", *pane) == str(folder)
             and hey("get", "PathReady", *pane) == "true", "installed file panel ready")
        yield
    finally:
        if process.poll() is None:
            hey("quit")
            process.wait(timeout=15)


def exercise(root):
    old, new = root / "old", root / "new"
    old.mkdir()
    new.mkdir()
    saved_batch = {old / "raw-A.txt": b"old A", old / "raw-B.txt": b"old B"}
    current_batch = {new / "raw-C.txt": b"new C\x00", new / "raw-D.txt": b"new D"}
    for path, data in (saved_batch | current_batch).items():
        path.write_bytes(data)
    old_before = snapshot(old)
    with browser(old):
        open_batch(saved_batch)
        click("load-recipe")
        wait(lambda: text("recipe status") == "No saved rename recipe.", "missing recipe is reported")
        assert not store.exists()
        field("Prefix:", "sorted-")
        field("Find:", "raw")
        field("Replace with:", "ready")
        click("update-preview")
        wait(lambda: text("rename status") == "2 name changes" and enabled("apply-rename"),
             "rules preview the old selection")
        click("save-recipe")
        wait(lambda: text("recipe status") == "Rules saved. Files are unchanged.", "rules saved")
        saved = store.read_bytes()
        assert all(str(path).encode() not in saved and path.name.encode() not in saved
                   for path in saved_batch)
        print("PASS settings bytes contain neither old names nor old paths",
              hashlib.sha256(saved).hexdigest())
        close_batch()
        assert snapshot(old) == old_before

    assert store.read_bytes() == saved
    with browser(new):
        open_batch(current_batch)
        click("load-recipe")
        wait(lambda: text("recipe status") == "Recipe loaded. Review the new preview."
             and text("rename status") == "2 name changes" and enabled("apply-rename"),
             "new process loads rules and previews the two newly selected files")
        before_cancel = snapshot(new)
        close_batch()
        assert snapshot(new) == before_cancel and snapshot(old) == old_before
        assert store.read_bytes() == saved
        print("PASS Close leaves both batches and the saved recipe unchanged")

        open_batch(current_batch)
        occupied = new / "sorted-ready-C.txt"
        occupied.write_bytes(b"someone else's target")
        collision_state = snapshot(new)
        click("load-recipe")
        wait(lambda: "blocked rows" in text("rename status") and not enabled("apply-rename"),
             "loading checks a newly occupied target and blocks Apply")
        assert snapshot(new) == collision_state
        occupied.unlink()

        store.write_bytes(b"not a recipe")
        click("load-recipe")
        wait(lambda: "decode settings" in text("recipe status"),
             "corrupt stored recipe is rejected")
        assert not enabled("apply-rename") and snapshot(new) == before_cancel
        assert store.read_bytes() == b"not a recipe"
        store.write_bytes(saved)

        guard = new / "raw-unselected.txt"
        guard.write_bytes(b"not selected")
        guard_before = (guard.stat().st_ino, guard.read_bytes())
        click("load-recipe")
        wait(lambda: text("recipe status") == "Recipe loaded. Review the new preview."
             and text("rename status") == "2 name changes" and enabled("apply-rename"),
             "retry freshly previews after the conflict is removed")
        click("apply-rename")
        expected = {"sorted-ready-C.txt": current_batch[new / "raw-C.txt"],
                    "sorted-ready-D.txt": current_batch[new / "raw-D.txt"],
                    guard.name: guard_before[1]}
        wait(lambda: {path.name for path in new.iterdir()} == set(expected)
             and hey("get", "Busy", *pane) == "false", "Apply renames only the new frozen selection")
        after = snapshot(new)
        assert {name: data for name, (_, data) in after.items()} == expected
        assert after[guard.name] == guard_before and snapshot(old) == old_before
        assert store.read_bytes() == saved
        print("PASS re-read exact output names and SHA-256:",
              {name: hashlib.sha256(data).hexdigest() for name, data in expected.items()})


if __name__ == "__main__":
    assert not store.exists(), "Use an isolated recipe setting."
    assert subprocess.run(["hey", "-o", support["SIGNATURE"], "count", "Window"],
                          capture_output=True).returncode != 0
    with tempfile.TemporaryDirectory(prefix="listi-a04-recipe-", dir="/boot/home") as scratch:
        exercise(Path(scratch))
