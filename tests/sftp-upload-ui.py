#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Check an ordinary two-panel upload, including independent server bytes.

Use a private Haiku guest with Listi closed. Start tests/network-failure-fixture.py
on the host, forward guest 127.0.0.1:2222 to host 127.0.0.1:2222, and copy its
generated known_hosts and both this script and multiwindow-installed.py to the
guest. Supply the same one-argument SSH wrapper used by run-network-interruptions:

  python3 tests/sftp-upload-ui.py host ./network/share --ssh ./ssh \
      --guest-tests /boot/home/listi/tests --known-hosts /boot/home/test-known-hosts

Add --empty for a zero-byte source or --app to check a specific native build.
Use --protocol ftp or ftps with a suitable fixture and forwarded passive ports.
The source is copied beside a pre-existing namesake on those protocols. For FTPS,
configure the guest's SSL_CERT_FILE for the fixture CA, not an insecure connection.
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
        occupied = folder / NAME
        if args.protocol != "sftp" or args.skip_existing:
            occupied.write_bytes(b"other writer")
        command = ["python3", str(args.guest_tests / Path(__file__).name), "guest",
                   folder.name, "--port", str(args.port), "--protocol", args.protocol,
                   "--known-hosts", args.known_hosts,
                   "--app", args.app]
        if args.empty:
            command.append("--empty")
        if args.abort:
            command.append("--abort")
        if args.skip_existing:
            command.append("--skip-existing")
        subprocess.run([str(args.ssh.resolve()), shlex.join(command)], check=True, timeout=120)
        print("Independent server filesystem:", flush=True)
        if args.skip_existing:
            verify(folder, b"other writer")
        elif args.protocol == "sftp":
            verify(folder, payload(args.empty))
        else:
            others = [p for p in folder.iterdir() if p != occupied]
            if occupied.read_bytes() != b"other writer" or len(others) != (0 if args.abort else 1):
                raise RuntimeError("Existing destination changed or unexpected file count")
            if args.abort:
                print("PASS aborted before writing, occupied name unchanged")
                return
            if others[0].is_symlink() or others[0].read_bytes() != payload(args.empty):
                raise RuntimeError("Server-assigned file has the wrong contents")
            print(f"PASS occupied name unchanged, server-assigned file: {others[0].name!r}")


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
    target = f"{args.protocol}://127.0.0.1:{args.port}/{args.folder}"
    known_hosts = Path(args.known_hosts).resolve(strict=True) if args.protocol == "sftp" else None
    binary = Path(args.app).resolve(strict=True)
    print(f"Native candidate {binary}: SHA-256 {hashlib.sha256(binary.read_bytes()).hexdigest()}",
          flush=True)
    data = payload(args.empty)

    def prop(w, name):
        return hey("get", name, "of", "Window", w)

    def browser(source):
        return next((i for i, path in windows().items() if path == str(source)), None)

    def copy_menu(w):
        files = ["Menu", "Transfer and clipboard", "of", "Menu", "Files",
                 "of", "MenuBar", "of", "Window", w]
        for n in range(int(hey("count", "MenuItem", "of", *files))):
            item = ["MenuItem", n, "of", *files]
            try:
                label = hey("get", "Label", "of", *item)
            except subprocess.CalledProcessError:
                continue  # unlabelled separator
            if label == "Copy to other panel" or (label.startswith("Copy ") and "→" in label):
                if hey("get", "Enabled", "of", *item) != "true":
                    raise RuntimeError(f"Copy command is disabled: {label}")
                print("Using Files → Transfer and clipboard → " + label, flush=True)
                hey("do", *item)
                return
        raise RuntimeError("No directional Copy command in the Files menu")

    def connect_button(w):
        # Restrict the button search to the group containing the address field.
        parent = ["Window", w]
        while True:
            children = [["View", i, "of", *parent]
                        for i in range(int(hey("count", "View", "of", *parent)))]
            for child in children:
                if hey("get", "InternalName", "of", *child) == "network address":
                    pending = children.copy()
                    while pending:
                        view = pending.pop(0)
                        try:
                            if hey("get", "Label", "of", *view) == "Connect":
                                return view
                        except subprocess.CalledProcessError:
                            pass
                        pending.extend(["View", i, "of", *view]
                                       for i in range(int(hey("count", "View", "of", *view))))
                    raise RuntimeError("Missing Connect button")
                try:
                    hey("get", "Messenger", "of", "View", "network address", "of", *child)
                except subprocess.CalledProcessError:
                    continue
                parent = child
                break
            else:
                raise RuntimeError("Missing connection form")

    def answer_upload_prompt():
        for w in range(int(hey("count", "Window"))):
            try:
                summary = hey("get", "Text", "of", "View", "summary", "of", "Window", w)
            except subprocess.CalledProcessError:
                continue
            if args.skip_existing and "Destination exists" in summary:
                hey("let", "View", "Skip", "of", "Window", w, "do", "_KYD", "with", "bytes= ")
                return True
            if not args.skip_existing and summary == "Choose a name for this FTP upload:":
                choice = "Abort" if args.abort else "Server name (keep both)"
                hey("let", "View", choice, "of", "Window", w,
                    "do", "_KYD", "with", "bytes= ")
                return True
        return False

    def finished():
        for w in range(int(hey("count", "Window"))):
            try:
                summary = hey("get", "Text", "of", "View", "summary", "of", "Window", w)
            except subprocess.CalledProcessError:
                continue
            expected = ("Copy: 0 completed, 0 skipped, 0 errors. Cancelled" if args.abort
                        else "Copy: 1 completed, 0 skipped, 0 errors")
            if args.skip_existing:
                expected = "Copy: 0 completed, 1 skipped, 0 errors"
            if summary.startswith(expected):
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
            menu(w, "Connect to server...", "Connections", "Listi")
            wait(lambda: hey("get", "InternalName", "of", "View", "network address", "of",
                             "Window", w) == "network address", "Connect dialog")
            fields = {"network address": target, "network username": "listitest",
                      "network password": "fixture-only"}
            if known_hosts:
                fields.update({"known hosts": known_hosts, "ssh key": ""})
            for name, value in fields.items():
                hey("set", "Value", "of", "View", name, "of", "Window", w, "to", value)
            hey("let", *connect_button(w), "do", "_KYD", "with", "bytes= ")
            wait(lambda: browser(target) is not None and prop(browser(target), "PathReady") == "true",
                 f"authenticated {args.protocol.upper()} pane")
            w = browser(target)
            hey("set", "DestinationPath", "of", "Window", w, "to", target)
            hey("set", "SourcePath", "of", "Window", w, "to", source)
            wait(lambda: browser(source) is not None and prop(browser(source), "DestinationPath") == target
                 and prop(browser(source), "PathReady") == "true", "local source and remote destination ready")
            w = browser(source)
            menu(w, "Operations", "Listi")
            hey("set", "Active", "of", "Window", browser(source), "to", "true")
            menu(browser(source), "All", "Select")  # exactly one file in the private source folder
            copy_menu(browser(source))
            if args.protocol != "sftp" or args.skip_existing:
                wait(answer_upload_prompt, "answered the upload prompt")
            wait(finished, "queue reported the expected outcome", timeout=45)
            wait(lambda: prop(browser(source), "Busy") == "false", "queue idle")
            print("Retained local source:", flush=True)
            verify(source, data)
            menu(browser(source), "Quit Listi", "Windows", "Files")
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
        side.add_argument("--protocol", choices=("sftp", "ftp", "ftps"), default="sftp")
        side.add_argument("--known-hosts", default="", help="guest path to the fixture's known_hosts")
        side.add_argument("--port", type=int, default=2222, help="guest loopback server port")
        side.add_argument("--app", default="/boot/system/apps/Listi")
        side.add_argument("--empty", action="store_true")
        side.add_argument("--skip-existing", action="store_true", help="skip an occupied SFTP name")
        side.add_argument("--abort", action="store_true", help="abort at the FTP/FTPS naming prompt")
    options = parser.parse_args()
    if options.protocol == "sftp" and (options.abort or not options.known_hosts):
        parser.error("SFTP requires --known-hosts and does not have an FTP naming prompt")
    if options.skip_existing and options.protocol != "sftp":
        parser.error("--skip-existing is for SFTP; FTP/FTPS use a unique server name")
    (host if options.side == "host" else guest)(options)
