#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Exercise production witness and inventory through a Linux fixture adapter."""

import fcntl
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

SIZE = 2 * 1024 * 1024
DATA = hashlib.shake_256(b"Listi J4 integrated fixture").digest(SIZE)


def run(binary, inventory, command, *args, status=0):
    result = subprocess.run([binary, command, inventory, *map(str, args)],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == status, (command, result.returncode, result.stdout, result.stderr)
    return result.stdout, result.stderr


def stop(binary, inventory, source, target, percent):
    run(binary, inventory, "copy", source, target, percent, status=75)
    return next(path for path in target.parent.glob(".listi-copy-*.tmp"))


def measured(output, offset):
    counts = re.fullmatch(r"payload_bytes=(\d+) verification_bytes=(\d+) fixture_publication_bytes=0\n", output)
    assert counts, output
    assert int(counts[1]) == SIZE - offset, output
    assert int(counts[2]) == SIZE // 4 + 2 * offset + 2 * SIZE, output
    print(output.strip())


def main():
    binary = Path(sys.argv[1]).resolve(strict=True)
    scratch = Path(sys.argv[2]) if len(sys.argv) > 2 else Path("/dev/shm")
    usage = shutil.disk_usage(scratch)
    assert usage.free - 8 * SIZE >= usage.total // 10, "Keep at least 10% free for the fixture"
    with tempfile.TemporaryDirectory(prefix="listi-j4-recovery-", dir=scratch) as directory:
        root = Path(directory)
        source = root / "original"
        source.write_bytes(DATA)
        original = source.stat().st_ino
        target, inventory = root / "output", root / "inventory"

        run(binary, inventory, "copy", source, target, 0)
        assert target.read_bytes() == DATA and target.stat().st_ino != original
        assert run(binary, inventory, "review")[0].strip() == "No pending recovery records."
        assert not list(root.glob(".listi-copy-*.tmp"))
        target.unlink()

        for percent in (25, 50, 75):
            part = stop(binary, inventory, source, target, percent)
            offset = SIZE * percent // 100
            assert part.read_bytes() == DATA[:offset]
            assert "candidate=" not in run(binary, inventory, "journal")[0]
            with part.open("rb") as active:
                fcntl.flock(active, fcntl.LOCK_EX | fcntl.LOCK_NB)
                assert "candidate=" not in run(binary, inventory, "review")[0]
            assert f"candidate={target}" in run(binary, inventory, "review")[0]
            assert not target.exists()  # Review alone did not mutate either side.
            assert part.read_bytes() == DATA[:offset]
            run(binary, inventory, "resume", "occupied-late", status=1)
            assert target.read_bytes() == b"late occupant" and part.read_bytes() == DATA[:offset]
            assert "candidate=" not in run(binary, inventory, "review")[0]
            target.unlink()
            measured(run(binary, inventory, "resume", "confirm")[0], offset)
            assert target.read_bytes() == DATA and target.stat().st_ino != original
            assert not part.exists() and not list(inventory.iterdir())
            target.unlink()
            run(binary, inventory, "resume", "confirm", status=1)
            assert not target.exists()
        print("25/50/75% restart discovery, late occupant, delivery, cleanup, and replay verified")

        part = stop(binary, inventory, source, target, 50)
        identity = part.stat().st_ino
        run(binary, inventory, "resume", "cancel", status=1)
        offset = part.stat().st_size
        assert SIZE // 2 < offset < SIZE
        assert not target.exists() and part.read_bytes() == DATA[:offset]
        assert part.stat().st_ino == identity
        measured(run(binary, inventory, "resume", "confirm")[0], offset)
        assert target.read_bytes() == DATA and not part.exists()
        target.unlink()
        print("Cancellation of resumed suffix and new review/resume verified")

        for percent in (50, 100):
            part = stop(binary, inventory, source, target, percent)
            record, = inventory.iterdir()
            part_before, record_before = part.read_bytes(), record.read_bytes()
            part_stat, record_stat = part.stat(), record.stat()
            for mode, reason in (
                ("queue-drop", "Not enough available space"),
                ("verification-drop", "Not enough available space"),
                ("unknown", "Cannot determine available space"),
            ):
                _, error = run(binary, inventory, "resume-space", mode, status=1)
                assert reason in error and "new BFS file" in error, error
                assert not target.exists() and part.read_bytes() == part_before
                assert record.read_bytes() == record_before
                assert part.stat().st_ino == part_stat.st_ino and part.stat().st_mtime_ns == part_stat.st_mtime_ns
                assert record.stat().st_ino == record_stat.st_ino and record.stat().st_mtime_ns == record_stat.st_mtime_ns
                assert f"candidate={target}" in run(binary, inventory, "review")[0]
                print(f"{percent}% {mode}: {error.strip()}")
            measured(run(binary, inventory, "resume-space", "exact-fit")[0], len(part_before))
            assert target.read_bytes() == DATA and not part.exists() and not list(inventory.iterdir())
            target.unlink()
        print("One-byte shortage, changed capacity, unknown space, and exact-fit retry verified")

        # The inventory can surface only one candidate. The other checkpoint
        # remains untouched when the newest candidate is confirmed.
        older = root / "older-output"
        older_part = stop(binary, inventory, source, older, 25)
        run(binary, inventory, "copy", source, target, 50, status=75)
        summary = run(binary, inventory, "review")[0]
        assert f"candidate={target}" in summary and f"candidate={older}" not in summary
        measured(run(binary, inventory, "resume", "confirm")[0], SIZE // 2)
        assert target.read_bytes() == DATA and not older.exists()
        assert older_part.read_bytes() == DATA[:SIZE // 4]
        assert f"candidate={older}" in run(binary, inventory, "review")[0]
        target.unlink()
        print("Explicitly reviewed record only was resumed")

        # Rewrite an equal-length byte within the durable checkpoint.
        with older_part.open("r+b") as file:
            assert file.write(bytes([DATA[0] ^ 0xff])) == 1
        changed = older_part.read_bytes()
        _, error = run(binary, inventory, "resume", "confirm", status=1)
        assert "Saved copy prefix has changed" in error, error
        assert older_part.read_bytes() == changed and not older.exists()

        info = source.stat()
        modified = DATA[:-1] + bytes([DATA[-1] ^ 0xff])
        source.write_bytes(modified)
        os.utime(source, ns=(info.st_atime_ns, info.st_mtime_ns))
        assert source.stat().st_ino == original and source.stat().st_size == SIZE
        assert "candidate=" not in run(binary, inventory, "review")[0]
        run(binary, inventory, "resume", "confirm", status=1)

        replacement = root / "new-source"
        replacement.write_bytes(modified)
        replacement.replace(source)
        assert source.stat().st_ino != original and source.stat().st_size == SIZE
        assert "candidate=" not in run(binary, inventory, "review")[0]
        run(binary, inventory, "resume", "confirm", status=1)
        assert older_part.read_bytes() == changed and not older.exists()
        print("Same-size changed part, in-place changed source and replaced source all refused")


if __name__ == "__main__":
    main()
