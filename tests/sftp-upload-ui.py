#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check an ordinary two-panel SFTP upload, including independent server bytes.

Use a private Haiku guest with Listi closed. Start tests/network-failure-fixture.py
on the host, forward guest 127.0.0.1:2222 to host 127.0.0.1:2222, and copy its
generated known_hosts and both this script and multiwindow-installed.py to the
guest. Supply the same one-argument SSH wrapper used by run-network-interruptions:

  python3 tests/sftp-upload-ui.py host ./network/share --ssh ./ssh \
      --guest-tests /boot/home/listi/tests --known-hosts /boot/home/test-known-hosts

Add --empty for a zero-byte source or --app to check a specific native build.
The host owns only its new temporary subfolder, never the whole fixture.
"""
import argparse
import hashlib
from pathlib import Path
import runpy
import shlex
import subprocess
import tempfile

NAME = "Fjord # ø & 100%.bin"


def payload(empty):
    return b"" if empty else bytes(range(256)) * 8192 + b"\x00Listi-5291\xff\x80"


def verify(folder, data):
    names = sorted(entry.name for entry in folder.iterdir())
    if names != [NAME]:
        raise RuntimeError(f"Expected only {NAME!r} in {folder}; found {names!r}")
    file = folder / NAME
    if file.is_symlink() or not file.is_file() or file.read_bytes() != data:
        raise RuntimeError(f"File type or bytes differ: {file}")
    print(f"PASS {file.name!r}: {len(data)} bytes, SHA-256 {hashlib.sha256(data).hexdigest()}",
          flush=True)


def host(args):
    with tempfile.TemporaryDirectory(prefix="listi-ui-", dir=args.share) as output:
        folder = Path(output)
        command = ["python3", str(args.guest_tests / Path(__file__).name), "guest",
                   folder.name, "--port", str(args.port), "--known-hosts", args.known_hosts,
                   "--app", args.app]
        if args.empty:
            command.append("--empty")
        subprocess.run([str(args.ssh.resolve()), shlex.join(command)], check=True, timeout=120)
        print("Independent server filesystem:", flush=True)
        verify(folder, payload(args.empty))


def guest(args):
    if not args.folder.startswith("listi-ui-") or Path(args.folder).name != args.folder:
        raise ValueError("Use the new fixture subfolder created by the host driver.")
    support = runpy.run_path(str(Path(__file__).with_name("multiwindow-installed.py")))
    hey, menu, windows, wait = (support[k] for k in ("hey", "menu", "windows", "wait_for"))
    try:
        hey("count", "Window")
    except subprocess.CalledProcessError:
        pass
    else:
        raise RuntimeError("Listi is already running; use an idle test guest.")
    target = f"sftp://127.0.0.1:{args.port}/{args.folder}"
    known_hosts = Path(args.known_hosts).resolve(strict=True)
    binary = Path(args.app).resolve(strict=True)
    print(f"Native candidate {binary}: SHA-256 {hashlib.sha256(binary.read_bytes()).hexdigest()}",
          flush=True)
    data = payload(args.empty)

    def prop(w, name):
        return hey("get", name, "of", "Window", w)

    def browser(source):
        return next((i for i, path in windows().items() if path == str(source)), None)

    def copy_menu(w):
        files = ["Menu", "Files", "of", "MenuBar", "of", "Window", w]
        for n in range(int(hey("count", "MenuItem", "of", *files))):
            item = ["MenuItem", n, "of", *files]
            try:
                label = hey("get", "Label", "of", *item)
            except subprocess.CalledProcessError:
                continue  # unlabelled separator
            if label == "Copy to other panel" or (label.startswith("Copy ") and "→" in label):
                if hey("get", "Enabled", "of", *item) != "true":
                    raise RuntimeError(f"Copy command is disabled: {label}")
                print("Using Files → " + label, flush=True)
                hey("do", *item)
                return
        raise RuntimeError("No directional Copy command in the Files menu")

    def finished():
        for w in range(int(hey("count", "Window"))):
            try:
                summary = hey("get", "Text", "of", "View", "summary", "of", "Window", w)
            except subprocess.CalledProcessError:
                continue
            if summary.startswith("Copy: 1 completed, 0 skipped, 0 errors"):
                print(summary, flush=True)
                return True
        return False

    with tempfile.TemporaryDirectory(prefix="listi-sftp-ui-", dir=Path.home()) as temporary:
        source = Path(temporary)
        (source / NAME).write_bytes(data)
        app = subprocess.Popen([str(binary), "--new-window", str(source)])
        try:
            wait(lambda: browser(source) is not None, "candidate browser opened source")
            w = browser(source)
            if prop(w, "Workspace") != "Tvískipt":
                menu(w, "Tvískipt: side-by-side file panels", "Workspace", "View")
            wait(lambda: prop(w, "Workspace") == "Tvískipt", "two-panel workspace")
            menu(w, "Connect to server...", "Listi")
            wait(lambda: hey("get", "InternalName", "of", "View", "network address", "of",
                             "Window", w) == "network address", "Connect dialog")
            fields = {"network address": target, "network username": "listitest",
                      "network password": "fixture-only", "known hosts": known_hosts, "ssh key": ""}
            for name, value in fields.items():
                hey("set", "Text", "of", "View", 0, "of", "View", name, "of", "Window", w, "to", value)
            # The real Connect form explicitly accepts Enter in its address field.
            hey("let", "View", 0, "of", "View", "network address", "of", "Window", w,
                "do", "_KYD", "with", "bytes=\n")
            wait(lambda: browser(target) is not None and prop(browser(target), "PathReady") == "true",
                 "authenticated SFTP pane")
            w = browser(target)
            hey("set", "DestinationPath", "of", "Window", w, "to", target)
            hey("set", "SourcePath", "of", "Window", w, "to", source)
            wait(lambda: browser(source) is not None and prop(browser(source), "DestinationPath") == target
                 and prop(browser(source), "PathReady") == "true", "local source and SFTP destination ready")
            w = browser(source)
            menu(w, "Operations", "Listi")
            hey("set", "Active", "of", "Window", browser(source), "to", "true")
            menu(browser(source), "All", "Select")  # exactly one file in the private source folder
            copy_menu(browser(source))
            wait(finished, "Copy job acknowledged exactly one file", timeout=45)
            wait(lambda: prop(browser(source), "Busy") == "false", "queue idle")
            print("Retained local source:", flush=True)
            verify(source, data)
            menu(browser(source), "Quit Listi")
            if app.wait(timeout=10) != 0:
                raise RuntimeError("Candidate exited with failure")
        finally:
            support["stop"](app)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sides = parser.add_subparsers(dest="side", required=True)
    server = sides.add_parser("host")
    server.add_argument("share", type=Path)
    server.add_argument("--ssh", type=Path, required=True)
    server.add_argument("--guest-tests", type=Path, required=True)
    client = sides.add_parser("guest")
    client.add_argument("folder")
    for side in (server, client):
        side.add_argument("--known-hosts", required=True, help="guest path to the fixture's known_hosts")
        side.add_argument("--port", type=int, default=2222, help="guest loopback SFTP port")
        side.add_argument("--app", default="/boot/system/apps/Listi")
        side.add_argument("--empty", action="store_true")
    options = parser.parse_args()
    (host if options.side == "host" else guest)(options)
