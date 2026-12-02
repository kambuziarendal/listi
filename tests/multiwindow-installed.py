#!/usr/bin/env python3
"""Exercise the installed Haiku app. Run in a private guest with Listi closed."""
from collections import Counter
from contextlib import ExitStack
from pathlib import Path
import argparse
import os
import subprocess
import tempfile
import time
import zipfile

APP = "/boot/system/apps/Listi"
SIGNATURE = "application/x-vnd.Kambuzi-Lister"


def hey(*args):
    return subprocess.check_output(
        ["hey", "-o", SIGNATURE, *map(str, args)], text=True,
        timeout=4, stderr=subprocess.DEVNULL).strip()


def windows():
    result = {}
    # hey can report a successful but empty count during roster startup/shutdown.
    for index in range(int(hey("count", "Window") or 0)):
        try:
            result[index] = hey("get", "SourcePath", "of", "Window", index)
        except subprocess.CalledProcessError:
            pass  # Auxiliary windows do not implement SourcePath.
    return result


def wait_for(f, label, timeout=20):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            if f():
                print("PASS", label, flush=True)
                return
        except subprocess.CalledProcessError:
            pass
        time.sleep(0.1)
    raise RuntimeError(label)


def menu(index, name, *parents):
    args = ["do", "MenuItem", name]
    for parent in parents or ("Files",):
        args += ["of", "Menu", parent]
    hey(*args, "of", "MenuBar", "of", "Window", index)


def stop(process):
    if process.poll() is None:
        process.terminate()
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            process.wait(timeout=5)


def prompt_button(browser, label):
    # Inline buttons have labels but no Haiku scripting names. Follow only
    # branches containing the named question, then inspect its button row.
    parent = ["Window", browser]
    while True:
        count = int(hey("count", "View", "of", *parent))
        for i in range(count):
            child = ["View", i, "of", *parent]
            if hey("get", "InternalName", "of", *child) == "question":
                row = ["View", count - 1, "of", *parent]
                for j in range(int(hey("count", "View", "of", *row))):
                    button = ["View", j, "of", *row]
                    if hey("get", "Label", "of", *button) == label:
                        return button
                raise ValueError("Missing prompt button: " + label)
            try:
                hey("get", "Messenger", "of", "View", "question", "of", *child)
            except subprocess.CalledProcessError:
                continue
            parent = child
            break
        else:
            raise ValueError("Missing question")


def named_entries(root, browser):
    folder = root / "entry commands"
    folder.mkdir()
    source = folder / "input.txt"
    source.write_text("link fixture")
    for panel in ("SourcePath", "DestinationPath"):
        hey("set", panel, "of", "Window", browser, "to", folder)
    for command, label, output in (("link", "Relative link", "input.txt link"),
                                   ("nefl", "Create file", "New file"),
                                   ("mkdr", "Create folder", "New folder")):
        menu(browser, "Refresh", "Listi")
        wait_for(lambda: hey("get", "PathReady", "of", "Window", browser) == "true",
                 command + " refreshed panel")
        if command == "link":
            menu(browser, "All", "Select")
            menu(browser, "Create symbolic link...", "More file actions", "Files")
        elif command == "mkdr":
            menu(browser, "New folder")
        else:
            # New file is a context-menu-only command.
            hey("let", "Window", browser, "do", command)
        wait_for(lambda: hey("get", "InternalName", "of", "View", "question", "of", "Window", browser) == "question",
                 command + " name prompt")
        hey("let", *prompt_button(browser, label), "do", "_KYD", "with", "bytes= ")
        entry = folder / output
        wait_for(entry.exists, command + " created in refreshed panel")
        if command == "link":
            assert entry.is_symlink() and entry.resolve() == source
        elif command == "nefl":
            assert entry.is_file() and entry.read_bytes() == b""
        else:
            assert entry.is_dir() and not any(entry.iterdir())
    assert source.read_text() == "link fixture"


def selection_properties(browser, other, folder):
    names = ("two words.txt", "line\nbreak\n", "quote' and $shell")
    for name in names:
        (folder / name).write_bytes(b"selection fixture")
    hey("set", "SourcePath", "of", "Window", browser, "to", folder)
    wait_for(lambda: hey("get", "PathReady", "of", "Window", browser) == "true",
             "selection fixture scanned")
    def count(prop, window):
        return hey("count", prop, "of", "Window", window)
    assert count("SourceSelection", browser) == "0"
    menu(browser, "All", "Select")
    wait_for(lambda: count("SourceSelection", browser) == "3", "three selected rows")
    assert count("SourceSelection", other) == "0"
    assert count("DestinationSelection", browser) == "0"
    results = []
    for i in range(3):
        raw = subprocess.check_output(["hey", "-o", SIGNATURE, "get", "SourceSelection",
                                       str(i), "of", "Window", str(browser)], timeout=4)
        assert raw.endswith(b"\n")
        results.append(raw[:-1])
        # Exercise shell command substitution and the argument boundary too.
        subprocess.run(["sh", "-c", 'record=$(hey -o "$1" get SourceSelection "$2" of Window "$3" && printf .) || exit 1; '
                        'path=${record%?}; test "${path%?}" = "$4" && test -f "${path%?}"',
                        "selection", SIGNATURE, str(i), str(browser), raw[:-1]], check=True, timeout=6)
    assert sorted(results) == sorted(bytes(folder / name) for name in names)
    for args in (("get", "SourceSelection", "3"), ("get", "SourceSelection"),
                 ("set", "SourceSelection", "0")):
        command = [*args, "of", "Window", str(browser)]
        if args[0] == "set":
            command += ["to", "bad"]
        assert subprocess.run(["hey", "-o", SIGNATURE, *command], timeout=4).returncode != 0
    suites = subprocess.check_output(["hey", SIGNATURE, "getsuites", "of", "Window",
                                     str(browser)], timeout=4)
    for prop in ("suite/vnd.Kambuzi-Lister", "Workspace", "SourcePath", "DestinationPath",
                 "PathReady", "Busy", "SourceSelection", "DestinationSelection"):
        assert prop.encode() in suites
    assert hey("get", "Workspace", "of", "Window", browser)
    assert hey("get", "Busy", "of", "Window", browser) == "false"


def move_selection_history(root, browser):
    source = root / "History source"
    target = root / "History destination"
    source.mkdir()
    target.mkdir()
    payloads = {"two words.txt": b"first\x00file", "second.txt": b"other\nbytes"}
    identities = {}
    attribute = "Listi:ReviewMarker"
    markers = {}
    for number, (name, payload) in enumerate(payloads.items(), start=1):
        entry = source / name
        entry.write_bytes(payload)
        subprocess.run(["addattr", "-t", "int32", attribute, str(number), entry], check=True)
        markers[name] = subprocess.check_output(["catattr", "-r", attribute, entry])
        identities[name] = entry.stat()
    guard = target / "unrelated.txt"
    guard.write_bytes(b"leave me here")
    guard_stat = guard.stat()
    window = ("of", "Window", browser)

    def browse(folder):
        hey("set", "SourcePath", *window, "to", folder)
        wait_for(lambda: hey("get", "SourcePath", *window) == str(folder)
                 and hey("get", "PathReady", *window) == "true",
                 f"installed file history: opened {folder.name}")

    def verify(location, absent, label, original_move=False):
        wait_for(lambda: all((location / name).is_file() and not (absent / name).exists()
                             for name in payloads) and hey("get", "Busy", *window) == "false",
                 label)
        for name, payload in payloads.items():
            entry = location / name
            if original_move:
                assert os.path.samestat(identities[name], entry.stat())
            # BFS may republish a regular file under an exclusively reserved
            # name during replay. Its bytes and attributes must still match.
            assert entry.read_bytes() == payload
            assert subprocess.check_output(["catattr", "-r", attribute, entry]) == markers[name]
        assert os.path.samestat(guard_stat, guard.stat()) and guard.read_bytes() == b"leave me here"

    browse(source)
    menu(browser, "All", "Select")
    wait_for(lambda: hey("count", "SourceSelection", *window) == "2",
             "installed hey reports two selected files")
    assert {hey("get", "SourceSelection", i, *window) for i in range(2)} == {
        str(source / name) for name in payloads}
    menu(browser, "Cut")
    browse(target)
    menu(browser, "Paste into active folder")
    verify(target, source, "installed Cut and Paste moved the selected group", original_move=True)
    for command, location, absent in (("Undo file action", source, target),
                                      ("Redo file action", target, source)):
        item = ("of", "MenuItem", command, "of", "Menu", "Files", "of", "MenuBar", *window)
        wait_for(lambda: hey("get", "Enabled", *item) == "true", command + " is available")
        menu(browser, command)
        verify(location, absent, "installed " + command + " moved both files in one step")
    print("PASS installed hey selection, grouped file Undo/Redo, identities, bytes and unrelated file")


def run(root, cleanup, entries_only=False, selection_only=False):
    def launch(*args, cwd=None):
        process = subprocess.Popen([APP, *map(str, args)], cwd=cwd, stdin=subprocess.DEVNULL,
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        cleanup.callback(stop, process)
        return process

    first, second = map(str, (root / "alpha", root / "beta"))
    Path(first).mkdir()
    Path(second).mkdir()
    app = launch("--new-window", "alpha", cwd=root)

    def paths(*expected):
        wait_for(lambda: Counter(windows().values()) == Counter(expected),
                 "browser folders: " + ", ".join(expected))

    def index(path):
        return next(i for i, value in windows().items() if value == path)

    paths(first)
    if selection_only:
        launch("--new-window", second)
        paths(first, second)
        folder = root / "selection"
        folder.mkdir()
        browser = index(first)
        hey("set", "DestinationPath", "of", "Window", browser, "to", second)
        assert hey("get", "DestinationPath", "of", "Window", browser) == second
        selection_properties(browser, index(second), folder)
        hey("set", "SourcePath", "of", "Window", browser, "to", folder / "missing")
        wait_for(lambda: hey("get", "PathReady", "of", "Window", browser) == "true", "failed scan settled")
        assert subprocess.run(["hey", "-o", SIGNATURE, "count", "SourceSelection",
                               "of", "Window", str(browser)], timeout=4).returncode != 0
        menu(browser, "Quit Listi")
        assert app.wait(timeout=10) == 0
        return
    named_entries(root, index(first))
    browser = index(str(root / "entry commands"))
    if entries_only:
        menu(browser, "Quit Listi")
        assert app.wait(timeout=10) == 0
        return
    move_selection_history(root, browser)
    hey("set", "SourcePath", "of", "Window", browser, "to", first)
    paths(first)
    helper = Path(__file__).resolve().parents[1] / "build/native-audit-tests/file-clipboard"
    for route in ("Cut", "mixed Tracker", "archive"):
        base = root / route
        inputs = base / "inputs"
        inputs.mkdir(parents=True)
        source = inputs / "source.txt"
        source.write_bytes(b"installed Paste fixture")
        extra = inputs / "copied.txt"
        archive = base / "selection.zip"
        shown, held = base / "mount/shown", base / "held/shown"
        shown.mkdir(parents=True)
        browser = index(first)
        if route == "archive":
            with zipfile.ZipFile(archive, "w") as container:
                container.writestr(source.name, source.read_bytes())
            initial = "archive://" + str(archive) + "!/"
        else:
            initial = str(inputs)
        hey("set", "SourcePath", "of", "Window", browser, "to", initial)
        paths(initial)

        def ready():
            return hey("get", "PathReady", "of", "Window", browser).lower() == "true"

        wait_for(ready, "installed " + route + " source loaded")
        if route == "mixed Tracker":
            extra.write_bytes(b"retained Tracker copy")
            subprocess.run([helper, "mixed", source, extra], check=True, timeout=10)
        else:
            menu(browser, "All", "Select")
            menu(browser, "Copy" if route == "archive" else "Cut")
        hey("set", "SourcePath", "of", "Window", browser, "to", shown)
        paths(str(shown))
        wait_for(ready, "installed " + route + " destination loaded")
        # Rename an ancestor, not the watched directory itself. Its node still
        # exists unchanged; the visible path now traverses a different parent.
        shown.parent.rename(held.parent)
        shown.mkdir(parents=True)
        menu(browser, "Paste into active folder")

        def refusal():
            target = ("of", "View", "operation attention text", "of", "Window", browser)
            length = int(hey("count", "Text", *target) or 0)
            label = hey("get", "Text", "[0", "to", str(length) + "]", *target) if length else ""
            return "destination folder was replaced" in label and str(shown) in label

        wait_for(refusal, "installed " + route + " Paste reports replaced destination")
        assert source.read_bytes() == b"installed Paste fixture"
        assert not any(shown.iterdir()) and not any(held.iterdir())
        if route == "mixed Tracker":
            assert extra.read_bytes() == b"retained Tracker copy"
        if route == "archive":
            with zipfile.ZipFile(archive) as container:
                assert container.read(source.name) == b"installed Paste fixture"
        browser = index(str(shown))
        menu(browser, "Refresh", "Listi")
        wait_for(ready, "installed replacement folder reloaded")
        menu(browser, "Paste into active folder")

        def delivered():
            output = shown / source.name
            if not output.exists() or output.read_bytes() != b"installed Paste fixture":
                return False
            if route != "archive" and source.exists():
                return False
            copied = shown / extra.name
            return route != "mixed Tracker" or (copied.exists() and copied.read_bytes() == extra.read_bytes())

        wait_for(delivered, "installed " + route + " Paste retries into refreshed folder")
        assert (shown / source.name).read_bytes() == b"installed Paste fixture" and not any(held.iterdir())
        if route == "mixed Tracker":
            assert extra.read_bytes() == (shown / extra.name).read_bytes() == b"retained Tracker copy"
        if route == "archive":
            with zipfile.ZipFile(archive) as container:
                assert container.read(source.name) == b"installed Paste fixture"
        # Drop earlier operation messages and unread errors before the next case.
        wait_for(lambda: hey("get", "Busy", "of", "Window", index(str(shown))) == "false",
                 "installed " + route + " Paste finished")
        menu(index(str(shown)), "Quit Listi")
        assert app.wait(timeout=10) == 0
        app = launch("--new-window", first)
        paths(first)
    menu(index(first), "New window")
    paths(first, first)
    menu(index(first), "New window")
    paths(first, first, first)
    hey("set", "SourcePath", "of", "Window", index(first), "to", second)
    paths(first, first, second)
    menu(index(second), "Detach tab to Einn window", "Window")
    paths(first, first, second, "/boot/home")
    menu(index("/boot/home"), "Close window")
    paths(first, first, second)
    launch("--new-window", "beta", cwd=root)
    paths(first, first, second, second)
    subprocess.run(["open", APP], check=True, timeout=10)
    wait_for(lambda: len(windows()) == 5, "Tracker roster relaunch adds one browser")
    hey("set", "Active", "of", "Window", index(first), "to", "true")
    assert len(windows()) == 5
    print("PASS activation did not open another browser")
    menu(index(first), "Quit Listi")
    assert app.wait(timeout=10) == 0

    app = launch()
    wait_for(lambda: len(windows()) == 1, "cold default opens only one browser")
    menu(next(iter(windows())), "Close window")
    assert app.wait(timeout=10) == 0
    print("PASS closing the last browser exits Listi")


if __name__ == "__main__":
    args = argparse.ArgumentParser()
    args.add_argument("--named-entries-only", action="store_true")
    args.add_argument("--selection-only", action="store_true")
    options = args.parse_args()
    print("TEST installed multiwindow", flush=True)
    with tempfile.TemporaryDirectory(prefix="listi-multi-", dir="/boot/home") as folder:
        with ExitStack() as cleanup:
            run(Path(folder), cleanup, options.named_entries_only, options.selection_only)
    print("PASS installed multiwindow", flush=True)
