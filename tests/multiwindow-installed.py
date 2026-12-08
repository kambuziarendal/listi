#!/usr/bin/env python3
"""Exercise the installed Haiku app. Run in a private guest with Listi closed."""
from collections import Counter
from contextlib import ExitStack
from pathlib import Path
import argparse
import os
import re
import shlex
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
            menu(browser, "Create symbolic link...", "File tools", "Files")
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


def shell_recipe(guide, heading):
    sections = guide.split(f"\n## {heading}\n")
    assert len(sections) == 2, f"Expected one section named {heading!r}"
    body = sections[1].split("\n## ", 1)[0]
    examples = re.findall(r"^```sh\n(.*?)^```$", body, re.M | re.S)
    assert len(examples) == 1, f"Expected one shell example in {heading!r}"
    return examples[0]


def installed_scripting_examples(browser, folder, expected):
    guide = Path("/boot/system/documentation/packages/listi/docs/user/SCRIPTING.md").read_text()
    assert guide.splitlines()[0] == "# Scripting Listi with hey"
    discover = shell_recipe(guide, "1. Find the file window you mean")
    navigate = shell_recipe(guide, "2. Navigate and wait for a usable listing")
    collect = shell_recipe(guide, "3. Pass the current selection to a local tool")
    destination = folder.parent / "script destination"
    destination.mkdir()
    def fixture_path(example, assignment, path):
        assert example.splitlines().count(assignment) == 1
        return example.replace(assignment + "\n",
                               assignment.split("=")[0] + "=" + shlex.quote(str(path)) + "\n")
    discover = fixture_path(discover, "wanted=/boot/home", folder)
    navigate = fixture_path(navigate, "folder=/boot/home/Music", destination)
    # Check the window picked by the documented discovery loop, not window 0.
    discover += '\n[ "$w" = "$TEST_WINDOW" ] || exit 1\n'
    receipt = folder.parent / "scripting-ls.args"
    env = dict(os.environ, TEST_WINDOW=str(browser), TEST_RECEIPT=str(receipt))
    # Record the complete argument vector, including options, then run the real ls.
    intercept = 'ls() { printf "%s\\0" "$@" >> "$TEST_RECEIPT" && command ls "$@"; }\n'
    result = subprocess.check_output(["sh", "-c", intercept + discover + collect],
                                     env=env, timeout=30)
    assert b"suite/vnd.Kambuzi-Lister" in result
    opts, mode, *paths, terminator = receipt.read_bytes().split(b"\0")
    assert (opts, mode, terminator) == (b"-ld", b"--", b"") and sorted(paths) == expected
    # Keep the order check from the original single-entry recipe: the script
    # must pass exactly the indexed panel selection, including filename newlines.
    for index, path in enumerate(paths):
        raw = subprocess.check_output(["hey", "-o", SIGNATURE, "get", "SourceSelection",
                                       str(index), "of", "Window", str(browser)], timeout=4)
        assert raw == path + b"\n"
    # Navigation clears the selection; exercise it after the three-file recipe.
    result = subprocess.check_output(["sh", "-c", discover + navigate], env=env, timeout=30)
    assert b"Selected rows: 0" in result.splitlines()
    assert hey("get", "SourcePath", "of", "Window", browser) == str(destination)
    print("PASS installed SCRIPTING.md: window discovery, navigation and three exact ls arguments",
          flush=True)


def linked_panel_navigation(browser, root, view_menu):
    left, right = root / "paired-left", root / "paired-right"
    for side in (left, right):
        (side / "shared" / "deep").mkdir(parents=True)
    (left / "only-left").mkdir()
    window = ("of", "Window", browser)

    def visit(panel, directory):
        hey("set", panel, *window, "to", directory)

    def expect(source, destination):
        wait_for(lambda: hey("get", "PathReady", *window) == "true"
                 and hey("get", "SourcePath", *window) == str(source)
                 and hey("get", "DestinationPath", *window) == str(destination),
                 f"panel locations: {source}, {destination}")

    visit("SourcePath", left)
    visit("DestinationPath", right)
    expect(left, right)
    menu(browser, "Link panel roots", view_menu)
    visit("SourcePath", left / "shared")
    expect(left / "shared", right / "shared")
    visit("DestinationPath", right / "shared" / "deep")
    expect(left / "shared" / "deep", right / "shared" / "deep")
    visit("SourcePath", left / "only-left")
    expect(left / "only-left", right / "shared" / "deep")
    wait_for(lambda: "Counterpart folder missing" in hey(
        "get", "Text", "of", "View", "linked panel status", *window), "missing counterpart explained")
    assert not (right / "only-left").exists()
    menu(browser, "Return to linked roots", view_menu)
    expect(left, right)
    menu(browser, "Link panel roots", view_menu)
    visit("DestinationPath", right / "shared")
    expect(left, right / "shared")


def selection_properties(browser, other, folder):
    pane = ("of", "Window", browser)
    bar = ("MenuBar", *pane)
    views = [i for i in range(int(hey("count", "MenuItem", "of", *bar)))
             if hey("get", "Label", "of", "MenuItem", i, "of", *bar) == "View"]
    assert len(views) == 1
    menu(browser, "Tvískipt: side-by-side file panels", "Workspace", views[0])
    wait_for(lambda: hey("get", "Workspace", *pane) == "Tvískipt", "two file panels")

    linked_panel_navigation(browser, folder.parent, views[0])

    def selected(window, prop):
        address = ("of", "Window", str(window))
        count = int(hey("count", prop, *address))
        paths = []
        for i in range(count):
            raw = subprocess.check_output(["hey", "-o", SIGNATURE, "get", prop,
                                           str(i), *address], timeout=4)
            assert raw.endswith(b"\n")
            paths.append(raw[:-1])
        return sorted(paths)

    def refused(*command):
        reply = subprocess.run(["hey", "-o", SIGNATURE, *map(str, command)],
                               capture_output=True, timeout=4)
        # hey prints this on stdout only for a delivered Haiku error reply.
        assert reply.returncode == 1 and reply.stdout.startswith(b"error 0x"), reply

    def ready():
        return hey("get", "PathReady", *pane) == "true"

    def all_rows(window, n):
        menu(window, "All", "Select")
        wait_for(lambda: hey("count", "SourceSelection", "of", "Window", window) == str(n),
                 "selected %d rows in window %d" % (n, window))

    def files(directory, names):
        for name in names:
            (directory / name).write_bytes(b"selection fixture")
        return sorted(bytes(directory / name) for name in names)

    opposite = folder.parent / "opposite"
    opposite.mkdir()
    left = files(folder, ("two words.txt", "line\nbreak\n", "quote' and $shell"))
    right = files(opposite, ("right one", "right two"))
    separate = [bytes(folder.parent / "beta" / "other window")]
    wait_for(lambda: hey("get", "PathReady", "of", "Window", other) == "true", "other window ready")
    all_rows(other, 1)
    hey("set", "DestinationPath", *pane, "to", opposite)
    hey("set", "SourcePath", *pane, "to", folder)
    wait_for(ready, "local fixtures scanned")
    assert selected(browser, "SourceSelection") == []
    all_rows(browser, 3)
    menu(browser, "Switch panel", "Listi")
    wait_for(lambda: hey("get", "SourcePath", *pane) == str(opposite), "opposite panel active")
    all_rows(browser, 2)
    assert selected(browser, "SourceSelection") == right
    assert selected(browser, "DestinationSelection") == left
    menu(browser, "Switch panel", "Listi")
    wait_for(lambda: hey("get", "SourcePath", *pane) == str(folder), "original panel active")
    assert selected(browser, "SourceSelection") == left
    assert selected(browser, "DestinationSelection") == right
    assert selected(other, "SourceSelection") == separate

    refused("get", "SourceSelection", 3, *pane)
    refused("get", "SourceSelection", *pane)
    refused("set", "SourceSelection", 0, *pane, "to", "bad")
    installed_scripting_examples(browser, folder, left)
    assert selected(other, "SourceSelection") == separate
    archive = folder.parent / "selection.zip"
    with zipfile.ZipFile(archive, "w") as container:
        container.writestr("member.txt", "archive only")
    hey("set", "SourcePath", *pane, "to", "archive://" + str(archive) + "!/")
    wait_for(ready, "local archive scanned")
    all_rows(browser, 1)
    refused("get", "SourceSelection", 0, *pane)
    suites = subprocess.check_output(["hey", SIGNATURE, "getsuites", "of", "Window",
                                     str(browser)], timeout=4)
    for prop in ("suite/vnd.Kambuzi-Lister", "Workspace", "SourcePath", "DestinationPath",
                 "PathReady", "Busy", "SourceSelection", "DestinationSelection"):
        assert prop.encode() in suites
    assert hey("get", "Workspace", "of", "Window", browser)
    assert hey("get", "Busy", "of", "Window", browser) == "false"
    hey("set", "SourcePath", *pane, "to", folder / "missing")
    wait_for(ready, "failed scan settled")
    refused("count", "SourceSelection", *pane)


def move_selection_history(root, browser, screenshots=None):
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

    def capture_target(name, expected_names):
        # The file assertions check disk contents; also wait for the visible
        # panel to catch up before taking a picture of the installed window.
        assert hey("get", "SourcePath", *window) == str(target)
        hey("set", "Active", *window, "to", "true")

        def rows_match():
            menu(browser, "All", "Select")
            count = int(hey("count", "SourceSelection", *window))
            return {hey("get", "SourceSelection", i, *window) for i in range(count)} == {
                str(target / entry) for entry in expected_names}

        wait_for(rows_match, "capture visible rows: " + name)
        image = screenshots / name
        subprocess.run(["screenshot", "-s", "-w", "-b", "-d", "1", str(image)],
                       check=True, timeout=10)
        if not image.is_file() or not image.stat().st_size:
            raise RuntimeError("Screenshot not saved: " + name)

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
    if screenshots:
        capture_target("before-undo.png", [*payloads, guard.name])
    for command, location, absent in (("Undo move: 2 files", source, target),
                                      ("Redo move: 2 files", target, source)):
        item = ("of", "MenuItem", command, "of", "Menu", "Files", "of", "MenuBar", *window)
        # A scripted MenuItem lookup does not open the menu. Listi binds the
        # current history step in MenusBeginning, just before displaying it.
        bar = ("View", "menu", *window)
        hey("let", *bar, "do", "_MDN", "with", "be:view_where=BPoint(5,5)")
        try:
            wait_for(lambda: hey("get", "Enabled", *item) == "true", command + " is available")
            menu(browser, command)
        finally:
            # Scripted invocation does not end native menu tracking. Select a
            # top-level menu with Right, then Space to finish tracking it.
            for key in ("\x1d", " "):
                hey("let", *bar, "do", "_KYD", "with", "bytes=" + key)
        verify(location, absent, "installed " + command + " moved both files in one step")
        if screenshots and location == source:
            capture_target("after-undo.png", [guard.name])
    print("PASS installed hey selection, grouped file Undo/Redo, identities, bytes and unrelated file")


def run(root, cleanup, entries_only=False, selection_only=False, screenshots=None):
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
        (Path(second) / "other window").write_bytes(b"independent fixture")
        launch("--new-window", second)
        paths(first, second)
        folder = root / "selection"
        folder.mkdir()
        browser = index(first)
        selection_properties(browser, index(second), folder)
        menu(browser, "Quit Listi", "Windows", "Files")
        assert app.wait(timeout=10) == 0
        return
    named_entries(root, index(first))
    browser = index(str(root / "entry commands"))
    if entries_only:
        menu(browser, "Quit Listi", "Windows", "Files")
        assert app.wait(timeout=10) == 0
        return
    move_selection_history(root, browser, screenshots)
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
        menu(index(str(shown)), "Quit Listi", "Windows", "Files")
        assert app.wait(timeout=10) == 0
        app = launch("--new-window", first)
        paths(first)
    menu(index(first), "New window", "Windows", "Files")
    paths(first, first)
    menu(index(first), "New window", "Windows", "Files")
    paths(first, first, first)
    hey("set", "SourcePath", "of", "Window", index(first), "to", second)
    paths(first, first, second)
    menu(index(second), "Detach tab to Einn window", "Window")
    paths(first, first, second, "/boot/home")
    menu(index("/boot/home"), "Close window", "Windows", "Files")
    paths(first, first, second)
    launch("--new-window", "beta", cwd=root)
    paths(first, first, second, second)
    subprocess.run(["open", APP], check=True, timeout=10)
    wait_for(lambda: len(windows()) == 5, "Tracker roster relaunch adds one browser")
    hey("set", "Active", "of", "Window", index(first), "to", "true")
    assert len(windows()) == 5
    print("PASS activation did not open another browser")
    menu(index(first), "Quit Listi", "Windows", "Files")
    assert app.wait(timeout=10) == 0

    app = launch()
    wait_for(lambda: len(windows()) == 1, "cold default opens only one browser")
    menu(next(iter(windows())), "Close window", "Windows", "Files")
    assert app.wait(timeout=10) == 0
    print("PASS closing the last browser exits Listi")


if __name__ == "__main__":
    args = argparse.ArgumentParser()
    args.add_argument("--named-entries-only", action="store_true")
    args.add_argument("--selection-only", action="store_true")
    args.add_argument("--screenshots", type=Path, help="new directory for installed Undo screenshots")
    options = args.parse_args()
    if options.screenshots:
        if options.selection_only or options.named_entries_only:
            args.error("--screenshots requires the full multiwindow workflow")
        options.screenshots = options.screenshots.resolve()
        options.screenshots.mkdir()
    print("TEST installed multiwindow", flush=True)
    with tempfile.TemporaryDirectory(prefix="listi-multi-", dir="/boot/home") as folder:
        with ExitStack() as cleanup:
            run(Path(folder), cleanup, options.named_entries_only, options.selection_only, options.screenshots)
    print("PASS installed multiwindow", flush=True)
