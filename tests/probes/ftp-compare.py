#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Run a command with LISTI_TEST_FTP_COMPARE pointing at a read-only FTP fixture.

For a QEMU user-network guest pass --guest-host 10.0.2.2 and forward the
environment variable to compare-selected-copy on the guest. Requires pyftpdlib.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
import threading

from pyftpdlib.authorizers import DummyAuthorizer
from pyftpdlib.filesystems import AbstractedFS
from pyftpdlib.handlers import FTPHandler
from pyftpdlib.servers import FTPServer


class FilteredListing(AbstractedFS):
    def format_mlsx(self, basedir, listing, perms, facts, ignore_err=True):
        if ignore_err:
            listing = [name for name in listing if name != "unlisted"]
        return super().format_mlsx(basedir, listing, perms, facts, ignore_err)


class Handler(FTPHandler):
    abstracted_fs = FilteredListing
    late_reads = 0
    downloads = {}

    def ftp_RETR(self, path):
        name = Path(path).name
        Handler.downloads[name] = Handler.downloads.get(name, 0) + 1
        if Handler.downloads[name] == 2:
            if name == "stale":
                # Same length and unchanged listing facts, different payload.
                path = str(Path(self.fs.root) / "replacement")
            elif name == "short":
                path = str(Path(self.fs.root) / "truncated")
        return super().ftp_RETR(path)


    def ftp_MLSD(self, path):
        folder = Path(path).name
        if folder == "late":
            Handler.late_reads += 1
        if folder == "denied" or (folder == "late" and Handler.late_reads > 1):
            self.respond("450 Directory listing unavailable.")
        else:
            super().ftp_MLSD(path)


def inventory(root):
    return {p.relative_to(root): p.read_bytes() for p in root.rglob("*") if p.is_file()}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--guest-host", default="127.0.0.1")
    parser.add_argument("--passive-port", type=int, help="fixed passive port for a loopback tunnel")
    parser.add_argument("command", nargs="+")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as scratch:
        root = Path(scratch)
        source = root / "source"
        (source / "sub").mkdir(parents=True)
        for folder in ("denied", "late"):
            (root / folder).mkdir()
            (root / folder / "not-empty").write_bytes(b"present")
        for name in ("same", "different", "unlisted", "sub/missing", "spare", "occupied", "stale", "short"):
            (source / name).write_bytes(b"ftp")
        (root / "replacement").write_bytes(b"NEW")
        (root / "truncated").write_bytes(b"f")
        original = inventory(root)
        if args.passive_port:
            Handler.passive_ports = [args.passive_port]
        Handler.authorizer = DummyAuthorizer()
        Handler.authorizer.add_anonymous(scratch, perm="elr")
        with FTPServer(("127.0.0.1", 0), Handler) as server:
            port = server.socket.getsockname()[1]
            thread = threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            env = dict(os.environ, LISTI_TEST_FTP_COMPARE=f"ftp://{args.guest_host}:{port}")
            subprocess.run(args.command, env=env, check=True)
        assert inventory(root) == original
        print("PASS FTP fixture: original source files and bytes unchanged.")
