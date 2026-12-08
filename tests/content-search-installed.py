#!/usr/bin/env python3
"""Exercise installed Find files, selectable content hits, and normal panel Copy."""
from pathlib import Path
from runpy import run_path
import hashlib
import os
import subprocess
import tempfile

support = run_path(str(Path(__file__).with_name("multiwindow-installed.py")))
hey, menu, wait = (support[key] for key in ("hey", "menu", "wait_for"))
dialog = ("of", "Window", "Listi: Find files")


def click(control):
    hey("let", "View", control, *dialog, "do", "_KYD", "with", "bytes= ")


def text(control):
    return hey("get", "Text", "of", "View", control, *dialog)


def check(root):
    source, destination = root / "source", root / "destination"
    child = source / "nested"
    child.mkdir(parents=True)
    destination.mkdir()
    needle = "ListiNeedle.[42]"
    selected_hit = source / "blue.txt"
    unchecked_hit = child / "red.txt"
    name_only = source / (needle + ".txt")
    wrong_case = child / "yellow.txt"
    payloads = {
        selected_hit: b"first\x00" + needle.encode(),
        unchecked_hit: b"x" * 65528 + needle.encode() + b"second",
        name_only: b"name-only distractor",
        wrong_case: needle.lower().encode(),
    }
    for path, data in payloads.items():
        path.write_bytes(data)
    alias = source / "alias"
    alias.symlink_to(selected_hit)
    guard = destination / "guard"
    guard.write_bytes(b"not part of search")
    guard_stat = guard.stat()
    initial = {path: path.stat() for path in payloads}
    process = subprocess.Popen([support["APP"], "--new-window", source])
    try:
        wait(lambda: str(source) in support["windows"]().values(), "main window")
        window = next(i for i, path in support["windows"]().items() if path == str(source))
        pane = ("of", "Window", window)
        bar = ("of", "MenuBar", *pane)
        menus = {hey("get", "Label", "of", "MenuItem", i, *bar): i
                 for i in range(int(hey("count", "MenuItem", *bar)))}

        menu(window, "Tvískipt: side-by-side file panels", "Workspace", menus["View"])
        wait(lambda: hey("get", "Workspace", *pane) == "Tvískipt", "two file panels")
        hey("set", "DestinationPath", *pane, "to", destination)
        wait(lambda: hey("get", "DestinationPath", *pane) == str(destination)
             and hey("get", "PathReady", *pane) == "true", "both panels ready")

        def select_all():
            menu(window, "All", "Select")
            count = int(hey("count", "SourceSelection", *pane))
            return {hey("get", "SourceSelection", i, *pane) for i in range(count)}

        menu(window, "Find files...", menus["Listi"])
        wait(lambda: hey("get", "Enabled", "of", "View", "start search", *dialog) == "true",
             "Listi > Find files")
        hey("set", "Value", "of", "View", "search expression", *dialog, "to", needle)
        click("start search")
        wait(lambda: "Complete snapshot: 1 results;" in text("search status"),
             "name mode sees only the name distractor")
        click("content search")
        click("start search")
        wait(lambda: "Complete snapshot: 2 results;" in text("search status"),
             "content mode sees both exact hits, including the block-boundary hit")
        click("open search list")
        wait(lambda: hey("get", "SourcePath", *pane).startswith("@query:")
             and hey("get", "PathReady", *pane) == "true", "Open as file list")
        assert "Content search:" in hey("get", "Title", *pane)
        assert select_all() == {str(selected_hit), str(unchecked_hit)}
        print("PASS file list selects both original paths, not the name, case, or link distractors")

        # A fresh scan must drop a no-longer-matching selection without changing
        # the other hit. It should include the same original again on retry.
        unchecked_hit.write_bytes(b"edited to no longer match")
        menu(window, "Refresh", menus["Listi"])
        wait(lambda: hey("get", "PathReady", *pane) == "true" and
             hey("count", "SourceSelection", *pane) == "1", "refresh removes the edited hit")
        assert select_all() == {str(selected_hit)}
        files = ("of", "Menu", "Transfer and clipboard", "of", "Menu", "Files", *bar)
        labels = [hey("get", "Label", "of", "MenuItem", i, *files)
                  for i in range(int(hey("count", "MenuItem", *files)))]
        copy_action, = (label for label in labels if label.startswith("Copy ") and " → " in label)
        menu(window, copy_action, "Transfer and clipboard", "Files")
        output = destination / selected_hit.name
        wait(lambda: output.is_file() and hey("get", "Busy", *pane) == "false",
             "normal Copy to other panel delivers the selected original")
        assert set(destination.iterdir()) == {output, guard}
        assert output.read_bytes() == payloads[selected_hit]
        assert os.path.samestat(guard_stat, guard.stat()) and guard.read_bytes() == b"not part of search"
        assert unchecked_hit.read_bytes() == b"edited to no longer match"
        for path, payload in payloads.items():
            assert os.path.samestat(initial[path], path.stat())
            if path != unchecked_hit:
                assert path.read_bytes() == payload
        assert alias.is_symlink() and alias.resolve() == selected_hit
        print("PASS exact copied bytes", hashlib.sha256(output.read_bytes()).hexdigest())
        print("PASS other originals, symlink, and destination guard unchanged")
        unchecked_hit.write_bytes(payloads[unchecked_hit])
        menu(window, "Refresh", menus["Listi"])
        wait(lambda: hey("get", "PathReady", *pane) == "true" and
             select_all() == {str(selected_hit), str(unchecked_hit)}, "refresh finds the restored hit")
        assert set(destination.iterdir()) == {output, guard}
    finally:
        if process.poll() is None:
            hey("quit")
            process.wait(timeout=15)


if __name__ == "__main__":
    if subprocess.run(["hey", "-o", support["SIGNATURE"], "count", "Window"],
                      capture_output=True).returncode == 0:
        raise SystemExit("Close existing Listi windows before running this private test.")
    with tempfile.TemporaryDirectory(prefix="listi-content-action-", dir="/boot/home") as scratch:
        check(Path(scratch))
