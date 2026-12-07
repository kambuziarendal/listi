#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise a saved local-copy checkpoint across independent CLI processes."""

import hashlib
import os
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile


SIZE = 2 * 1024 * 1024
PAYLOAD = hashlib.shake_256(b"Listi J4 restart fixture").digest(SIZE)


def identity(path):
    info = path.lstat()
    return info.st_dev, info.st_ino


def invoke(binary, *args, succeeds=True):
    result = subprocess.run([binary, *map(str, args)], capture_output=True,
                            text=True, timeout=30, check=False)
    if succeeds != (result.returncode == 0):
        raise AssertionError(f"{args[0]}: exit {result.returncode}; "
                             f"stdout={result.stdout!r}, stderr={result.stderr!r}")
    return result.stdout.strip()


def setup(binary, root, offset):
    root.mkdir()
    source, part, dest = (root / leaf for leaf in ("source", ".private-part", "result"))
    source.write_bytes(PAYLOAD)
    original = identity(source)
    ticket = invoke(binary, "checkpoint", source, part, offset)
    assert ticket and len(ticket.splitlines()) == 1, "expected one nonempty ticket line"
    assert identity(source) == original and source.read_bytes() == PAYLOAD
    assert not dest.exists(), "checkpoint must not publish the destination"
    mode = part.lstat().st_mode
    assert stat.S_ISREG(mode) and not mode & 0o077, "partial must be a private regular file"
    assert part.read_bytes() == PAYLOAD[:offset], "checkpoint must contain exactly the prefix"
    return source, part, dest, ticket


def resume(binary, paths, offset):
    source, part, dest, ticket = paths
    original, stage = identity(source), identity(part)
    counts = invoke(binary, "resume", source, part, dest, ticket)
    measured = re.fullmatch(r"payload_bytes=(\d+) verification_bytes=(\d+)", counts)
    assert measured, f"missing separate payload and verification counts: {counts!r}"
    payload_count, verification_count = map(int, measured.groups())
    assert payload_count == SIZE - offset, "resume must transfer only the missing suffix"
    assert verification_count >= SIZE, "full verification must be counted separately"
    assert stat.S_ISREG(dest.lstat().st_mode) and dest.read_bytes() == PAYLOAD
    assert identity(source) == original and source.read_bytes() == PAYLOAD
    assert identity(dest) != original, "destination must not alias the source"
    if part.exists():
        assert identity(part) == stage, "resume must not substitute another staging inode"
        assert part.read_bytes() == PAYLOAD, "retained stage does not contain the full payload"
    delivered = identity(dest)
    invoke(binary, "resume", source, part, dest, ticket, succeeds=False)
    assert identity(dest) == delivered and dest.read_bytes() == PAYLOAD, "replay replaced output"
    print(f"{offset * 100 // SIZE}%: {counts}; output and replay verified")


def rejected(binary, paths):
    source, part, dest, ticket = paths
    before = {path: (identity(path), path.read_bytes()) for path in (source, part)}
    occupied = (identity(dest), dest.read_bytes()) if dest.exists() else None
    invoke(binary, "resume", source, part, dest, ticket, succeeds=False)
    for path, expected in before.items():
        assert (identity(path), path.read_bytes()) == expected, f"rejected resume changed {path.name}"
    if occupied is None:
        assert not os.path.lexists(dest), "rejected resume created a destination"
    else:
        assert (identity(dest), dest.read_bytes()) == occupied, "occupied output changed"


def change_in_place(path, offset):
    info = path.stat()
    with path.open("r+b") as file:
        file.seek(offset)
        original = file.read(1)
        assert original
        file.seek(offset)
        file.write(bytes([original[0] ^ 0xff]))
    os.utime(path, ns=(info.st_atime_ns, info.st_mtime_ns))
    assert path.stat().st_size == info.st_size and identity(path) == (info.st_dev, info.st_ino)


def main():
    binary = Path(sys.argv[1]).resolve(strict=True)
    scratch = Path(sys.argv[2]) if len(sys.argv) > 2 else Path("/dev/shm")
    usage = shutil.disk_usage(scratch)
    if usage.free - 8 * SIZE < usage.total // 10:
        raise RuntimeError(f"Fixture would leave less than 10% free in {scratch}")
    with tempfile.TemporaryDirectory(prefix="listi-j4-", dir=scratch) as directory:
        root = Path(directory)
        for percent in (25, 50, 75):
            offset = SIZE * percent // 100
            case = root / str(percent)
            resume(binary, setup(binary, case, offset), offset)
            shutil.rmtree(case)

        offset = SIZE // 2
        paths = setup(binary, root / "changed-source", offset)
        change_in_place(paths[0], offset + 19)  # Outside the saved prefix.
        rejected(binary, paths)
        print("same-size source change outside the prefix refused")

        paths = setup(binary, root / "changed-part", offset)
        change_in_place(paths[1], offset - 19)
        rejected(binary, paths)
        print("same-size partial change refused")

        paths = setup(binary, root / "occupied-output", offset)
        paths[2].write_bytes(b"unrelated existing output\n")
        rejected(binary, paths)
        paths[2].unlink()  # Remove only the fixture; verify this ticket is still usable.
        resume(binary, paths, offset)
        print("occupied output refused before writes; retry verified")


if __name__ == "__main__":
    main()
