#!/usr/bin/env python3
"""Run on a private Haiku guest with Listi closed:
  python3 tests/file-board-ui.py /absolute/path/to/Listi

When prompted on stdout, drag the specified card with the mouse and press Enter.
A host controller can use the same prompts to drive a VM mouse. The test uses
the real View menu and reads BFS attributes independently. The read-only case
creates and mounts its own small private disk image, never a supplied device.
"""
import hashlib
from pathlib import Path
import re
import subprocess as sp
import sys
import tempfile
import time

from runpy import run_path

support = run_path(str(Path(__file__).with_name("multiwindow-installed.py")))
hey, menu, wait = (support[key] for key in ("hey", "menu", "wait_for"))
STATUS = "Listi:Status"


def run(*args):
    return sp.check_output([str(arg) for arg in args])


def attribute(path):
    value = sp.run(["catattr", "-r", STATUS, path], stdout=sp.PIPE, stderr=sp.DEVNULL)
    return value.stdout if value.returncode == 0 else None


def contents(folder):
    """Exclude mutable status and ctime; opening a file may update atime."""
    result = {}
    for path in sorted(folder.iterdir()):
        st = path.lstat()
        result[path.name] = (st.st_dev, st.st_ino, st.st_mode, st.st_size, st.st_mtime_ns,
                             hashlib.sha256(path.read_bytes()).hexdigest() if path.is_file()
                             and not path.is_symlink() else None)
    return result


def window(folder):
    return next((w for w, path in support["windows"]().items() if path == str(folder)), None)


def open_board(folder):
    wait(lambda: window(folder) is not None and
         hey("get", "PathReady", "of", "Window", window(folder)) == "true", "active local folder")
    # "View" is also a hey scripting specifier: resolve the named menu by
    # its displayed label rather than passing that ambiguous word as a name.
    bar = ["MenuBar", "of", "Window", window(folder)]
    index = next(i for i in range(int(hey("count", "MenuItem", "of", *bar)))
                 if hey("get", "Label", "of", "MenuItem", i, "of", *bar) == "View")
    item = ["MenuItem", "File board…", "of", "Menu", index, "of", *bar]
    assert hey("get", "Enabled", "of", *item) == "true"
    hey("do", *item)
    wait(lambda: hey("get", "Text", "of", "View", "file board folder", "of",
                     "Window", "File Board") == str(folder), "View opened board for the right folder")


def close_board():
    hey("let", "Window", "File Board", "do", "_QRQ")

    def closed():
        try:
            hey("get", "Title", "of", "Window", "File Board")
        except sp.CalledProcessError:
            return True
        return False
    wait(closed, "board closed")


def board_frame():
    raw = run("hey", support["SIGNATURE"], "get", "Frame", "of", "Window", "File Board").decode()
    return re.search(r"BRect\(([^)]+)\)", raw).group(1)


def gesture(card, source, target):
    rect = board_frame()
    print(f"DRAG {card} | {source} | {target} | {rect}", flush=True)
    if input().strip() != "":
        raise RuntimeError("Expected Enter after the drag")


def board_notice():
    return hey("get", "Text", "of", "View", "file board status", "of", "Window", "File Board")


def writable_case(folder):
    invoice = folder / "Invoice"
    invoice.write_bytes(b"\x00\xffindependent readback")
    run("addattr", "BoardTest:Marker", "untouched", invoice)
    receipt = folder / "Receipt"
    receipt.write_bytes(b"already finished")
    run("addattr", STATUS, "Done", receipt)
    (folder / "Archive").mkdir()
    (folder / "Alias").symlink_to(invoice)
    other = folder / "Other"
    other.write_bytes(b"not a board status")
    run("addattr", "-t", "int32", STATUS, "3", other)
    original = contents(folder)
    def attribute_rows():
        return {name: (kind.strip(), int(size), run("catattr", "-r", name, invoice))
                for kind, size, name in re.findall(r'^ *(.+?) +(\d+) +"([^"]+)" *$',
                    run("listattr", invoice).decode(), re.MULTILINE)}

    initial_attributes = attribute_rows()
    untouched = {p.name: run("listattr", "-l", p) for p in (other, receipt)}

    def check(expected):
        assert contents(folder) == original and attribute(invoice) == expected
        attrs = attribute_rows()
        if expected is not None:
            assert attrs.pop(STATUS) == ("Text", len(expected), expected)
        assert attrs == initial_attributes and attrs["BoardTest:Marker"][2] == b"untouched\0"
        assert {p.name: run("listattr", "-l", p) for p in (other, receipt)} == untouched
        assert (folder / "Alias").readlink() == invoice
        print("PASS independent readback:", invoice, expected, original["Invoice"], flush=True)

    open_board(folder)
    check(None)
    frame = board_frame()
    gesture("Invoice", "Draft", "In review")
    wait(lambda: attribute(invoice) == b"In review\0", "stored In review")
    check(b"In review\0")
    assert board_frame() == frame, "Saving status resized the board"
    close_board()
    open_board(folder)
    gesture("Invoice", "In review", "Done")
    wait(lambda: attribute(invoice) == b"Done\0", "reopened card moved to Done")
    check(b"Done\0")
    # Change the persisted value outside Listi. The old card cannot overwrite it.
    run("addattr", STATUS, "Draft", invoice)
    gesture("Invoice", "Done", "In review")
    wait(lambda: "changed" in board_notice().lower(), "stale write visibly rejected")
    check(b"Draft\0")
    close_board()
    open_board(folder)
    gesture("Invoice", "Draft", "Draft")  # confirm its location without a write
    check(b"Draft\0")
    close_board()


def undo_case(folder):
    card = folder / "Invoice"
    card.write_bytes(b"original payload")
    run("addattr", "BoardTest:Marker", "untouched", card)
    original = contents(folder)
    button = ("View", "undo board status", "of", "Window", "File Board")

    def undo():
        assert hey("get", "Enabled", "of", *button) == "true"
        hey("let", *button, "do", "_KYD", "with", "bytes= ")
        wait(lambda: hey("get", "Enabled", "of", *button) == "false", "undo consumed")

    open_board(folder)
    assert hey("get", "Enabled", "of", *button) == "false"
    gesture("Invoice", "Draft", "In review")
    wait(lambda: attribute(card) == b"In review\0", "first status set")
    undo()
    assert attribute(card) is None
    print("PASS restored absence of status, not explicit Draft", flush=True)

    run("addattr", STATUS, "Draft", card)
    hey("let", "View", "refresh file board", "of", "Window", "File Board",
        "do", "_KYD", "with", "bytes= ")
    gesture("Invoice", "Draft", "Done")
    wait(lambda: attribute(card) == b"Done\0", "explicit Draft changed")
    undo()
    assert attribute(card) == b"Draft\0"
    print("PASS restored explicit Draft bytes", flush=True)

    gesture("Invoice", "Draft", "Done")
    wait(lambda: attribute(card) == b"Done\0", "second change saved")
    run("addattr", STATUS, "In review", card)
    undo()
    assert "changed" in board_notice().lower() and attribute(card) == b"In review\0"
    assert contents(folder) == original and run("catattr", "-r", "BoardTest:Marker", card) == b"untouched\0"
    print("PASS refused later status; payload, identity and unrelated metadata unchanged", flush=True)

    gesture("Invoice", "In review", "Done")
    wait(lambda: attribute(card) == b"Done\0", "change before replacement")
    held = folder / "original"
    card.rename(held)
    card.write_bytes(b"replacement")
    run("addattr", STATUS, "Done", card)
    undo()
    assert attribute(card) == attribute(held) == b"Done\0"
    assert card.read_bytes() == b"replacement" and held.read_bytes() == b"original payload"
    print("PASS refused same-status replacement and left both files intact", flush=True)
    close_board()


def details_case(folder):
    """Interactive regression: actual Details rows, context menu and board drag."""
    card = folder / "Article"
    card.write_bytes(b"article")
    other = folder / "Other"
    other.write_bytes(b"control")
    run("addattr", STATUS, "external", other)
    original = contents(folder)
    print("In Details verify Article has a blank status and Other shows Unrecognized. "
          "Click Article once; press Enter without editing.", flush=True)
    input()
    assert attribute(card) is None
    print("Select both files: Set board status must be unavailable. Select Other "
          "alone: it must also be unavailable. Right-click Article alone and choose "
          "Set board status > In review. Press Enter.", flush=True)
    input()
    wait(lambda: attribute(card) == b"In review\0", "Details saved the selected lane")
    open_board(folder)
    gesture("Article", "In review", "Done")
    wait(lambda: attribute(card) == b"Done\0", "Board read Details and saved Done")
    close_board()
    print("Refresh Details. Is Article shown as Done and Other as Unrecognized? "
          "Type yes only after checking both rows.", flush=True)
    assert input() == "yes"
    assert attribute(other) == b"external\0" and contents(folder) == original
    print("PASS reciprocal Details/Board, independent BFS values and unchanged files")


def readonly_case(root, browser):
    image, mountpoint = root / "readonly.bfs", root / "mount"
    mountpoint.mkdir()
    with image.open("xb") as file:
        file.truncate(16 * 1024 * 1024)
    run("mkfs", "-q", "-t", "bfs", image, "ListiBoardQA")
    registration = run("diskimage", "register", image).decode()
    mounted = False
    try:
        device = re.search(r'"(/dev/disk/virtual/files/[0-9]+/raw)"', registration).group(1)
        run("mount", device, mountpoint)
        mounted = True
        folder = mountpoint / "ReadOnly"
        folder.mkdir()
        brief = folder / "Brief"
        brief.write_bytes(b"read-only board")
        run("addattr", STATUS, "In review", brief)
        run("unmount", mountpoint)
        mounted = False
        run("mount", "-ro", device, mountpoint)
        mounted = True
        original = contents(folder)
        denied = sp.run(["addattr", STATUS, "Done", brief], capture_output=True)
        assert denied.returncode != 0 and attribute(brief) == b"In review\0"
        print("PASS independent BFS write refusal:", denied.stderr.decode().strip(), flush=True)
        hey("set", "SourcePath", "of", "Window", window(browser), "to", folder)
        open_board(folder)
        gesture("Brief", "In review", "Done")
        wait(lambda: "no status changed" in board_notice().lower(), "read-only drop visibly refused")
        assert attribute(brief) == b"In review\0" and contents(folder) == original
        print("PASS read-only BFS retained bytes, identity and In review:", board_notice(), flush=True)
        gesture("Brief", "In review", "In review")  # still in its original column
        close_board()
        hey("set", "SourcePath", "of", "Window", window(folder), "to", browser)
        wait(lambda: window(browser) is not None, "left test volume")
    finally:
        if mounted:
            run("unmount", mountpoint)
        run("diskimage", "unregister", image)


def main(binary):
    try:
        hey("count", "Window")
    except sp.CalledProcessError:
        pass
    else:
        raise RuntimeError("Close Listi before using this private GUI fixture.")
    with tempfile.TemporaryDirectory(prefix="listi-board-", dir=Path.home()) as work:
        root = Path(work)
        folder = root / "Board"
        folder.mkdir()
        app = sp.Popen([binary, "--new-window", folder])
        try:
            if "--undo" in sys.argv[2:]:
                undo_case(folder)
            elif "--details" in sys.argv[2:]:
                details_case(folder)
            else:
                writable_case(folder)
                readonly_case(root, folder)
            menu(window(folder), "Quit Listi", "Windows", "Files")
            assert app.wait(timeout=15) == 0
        finally:
            support["stop"](app)


if __name__ == "__main__":
    main(Path(sys.argv[1]).resolve(strict=True))
