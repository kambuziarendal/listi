#!/usr/bin/env python3
"""Exercise View > Compare folders in a private Haiku guest with Listi closed."""
from contextlib import ExitStack
from pathlib import Path
from runpy import run_path
import hashlib
import os
import subprocess
import tempfile

support = run_path(str(Path(__file__).with_name("multiwindow-installed.py")))
hey, menu, wait = (support[key] for key in ("hey", "menu", "wait_for"))
dialog = ("of", "Window", "Listi: Compare folders")


def click(control):
    hey("let", "View", control, *dialog, "do", "_KYD", "with", "bytes= ")


def text(control):
    view = ("of", "View", control, *dialog)
    length = int(hey("count", "Text", *view) or 0)
    return hey("get", "Text", "[0", "to", f"{length}]", *view) if length else ""


def review():
    click("review project copies")
    wait(lambda: hey("get", "Enabled", "of", "View", "confirm compared copy", *dialog) == "true",
         "explicit review before writing")
    preview = text("compare detail")
    print(preview, flush=True)
    return preview


def receipt(expected):
    wait(lambda: expected in text("compare summary"), expected)


def check_project(root):
    source, destination = root / "Source", root / "Project"
    source.mkdir()
    destination.mkdir()
    for name, value in {"changed": b"NEXT", "new": b"new\x00file", "same": b"same"}.items():
        (source / name).write_bytes(value)
    for name, value in {"changed": b"ORIG", "same": b"same", "target-only": b"keep"}.items():
        (destination / name).write_bytes(value)
    subprocess.run(["addattr", "Test:Project", "source tag", source / "changed"], check=True)
    subprocess.run(["addattr", "Test:Project", "original tag", destination / "changed"], check=True)
    def tag(path):
        return subprocess.check_output(["catattr", "-r", "Test:Project", path])
    src_tag, dst_tag = tag(source / "changed"), tag(destination / "changed")
    assert src_tag != dst_tag
    process = subprocess.Popen([support["APP"], "--new-window", source])
    try:
        wait(lambda: str(source) in support["windows"]().values(), "installed main window")
        window = next(i for i, path in support["windows"]().items() if path == str(source))
        hey("set", "DestinationPath", "of", "Window", window, "to", destination)
        wait(lambda: hey("get", "DestinationPath", "of", "Window", window) == str(destination)
             and hey("get", "PathReady", "of", "Window", window) == "true", "both panels ready")
        bar = ("of", "MenuBar", "of", "Window", window)
        view = next(i for i in range(int(hey("count", "MenuItem", *bar)))
                    if hey("get", "Label", "of", "MenuItem", i, *bar) == "View")
        menu(window, "Compare folders...", view)
        wait(lambda: hey("get", "Enabled", "of", "View", "review project copies", *dialog) == "true",
             "project plan available from View menu")
        with ExitStack() as stack:
            pins = {p: (stack.enter_context(p.open("rb")), p.read_bytes()) for p in destination.iterdir()}
            preview = review()
            assert "changed → changed.incoming" in preview and "new → new" in preview
            assert str(destination) in preview and str(source) in preview
            assert all(name not in preview for name in ("target-only →", "same →"))
            assert set(destination.iterdir()) == set(pins)
            click("compare cancel")
            wait(lambda: hey("get", "Enabled", "of", "View", "review project copies", *dialog) == "true",
                 "cancelled review")
            assert set(destination.iterdir()) == set(pins)
            review()
            click("confirm compared copy")
            receipt("2 copied, 0 not confirmed copied")
            assert set(destination.iterdir()) == set(pins) | {destination/"new", destination/"changed.incoming"}
            assert tag(destination/"changed.incoming") == src_tag and tag(destination/"changed") == dst_tag
            for p, (pin, original) in pins.items():
                assert os.path.samestat(os.fstat(pin.fileno()), p.stat()) and p.read_bytes() == original
            for output, original in [("changed.incoming", "changed"), ("new", "new")]:
                content = (destination/output).read_bytes()
                assert content == (source/original).read_bytes()
                print(output, hashlib.sha256(content).hexdigest())

        for name in ["occupied", "stale-source", "stale-target"]:
            (source/name).write_bytes(b"new revision")
            (destination/name).write_bytes(b"original")
        preview = review()
        for name in ["occupied", "stale-source", "stale-target"]:
            assert f"{name} → {name}.incoming" in preview
        assert "Not planned:" in preview and "changed: " in preview
        (destination/"occupied.incoming").write_bytes(b"other user")
        (source/"stale-source").write_bytes(b"edited after comparison")
        (destination/"stale-target").write_bytes(b"new destination revision")
        before = {p: (p.stat(), p.read_bytes()) for p in destination.iterdir()}
        click("confirm compared copy")
        receipt("0 copied, 3 not confirmed copied")
        assert set(destination.iterdir()) == set(before)
        for path, (stat, content) in before.items():
            assert os.path.samestat(path.stat(), stat) and path.read_bytes() == content
        for name in ["stale-source.incoming", "stale-target.incoming"]:
            (destination / name).write_bytes(b"already reviewed")
        click("review project copies")
        receipt("No project files are ready to copy.")
        assert hey("get", "Enabled", "of", "View", "confirm compared copy", *dialog) == "false"
        assert "Not planned:" in text("compare detail")
        print("PASS original bytes, identities, attributes and unrelated files; late name and changed revisions preserved")
    finally:
        if process.poll() is None:
            hey("quit")
            process.wait(timeout=15)


if __name__ == "__main__":
    if subprocess.run(["hey", "-o", support["SIGNATURE"], "count", "Window"],
                      capture_output=True).returncode == 0:
        raise SystemExit("Close existing Listi windows before running this private test.")
    with tempfile.TemporaryDirectory(prefix="listi-project-copy-", dir="/boot/home") as scratch:
        check_project(Path(scratch))
