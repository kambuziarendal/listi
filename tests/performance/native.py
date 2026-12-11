"""Run on Haiku after a native release build. Prints JSON lines and a summary."""
import argparse
import json
import os
import platform
import runpy
import shlex
import shutil
import statistics
import subprocess
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--volume", type=Path, required=True, help="folder on a BFS test volume")
parser.add_argument("--machine", required=True, help="free-text description of the system")
parser.add_argument("--repetitions", type=int, default=7)
parser.add_argument("--engine-repetitions", type=int, default=2, help="rounds that add the diagnostic")
parser.add_argument("--listing-repetitions", type=int, default=11)
parser.add_argument("--files", type=int, default=10000)
parser.add_argument("--large-mib", type=int, default=512)
parser.add_argument("--output", type=Path, help="also write the JSON lines here")
args = parser.parse_args()
if min(args.repetitions, args.listing_repetitions, args.files, args.large_mib) < 1:
    parser.error("counts and sizes must be positive")

config = runpy.run_path(str(ROOT / "tests/run-native-audit.py"))["build_configuration"]()
objects = [p for p in shlex.split(config["objects"])
           if Path(p).name not in {"App.o", "SelfTest.o", "VirtualTest.o"}]
WRAPS = ["mkstemp", "close", "fs_write_attr", "fsync", "read", "write", "_ZN5Listi6Sha2566UpdateEPKvm", "_ZNK5BNode8ReadAttrEPKcjlPvm",
         "_ZN5BNode9WriteAttrEPKcjlPKvm", "_ZN5Listi3RunERKNS_3JobERKNS_5HooksE",
         "_Z12SettingsPathPKc"]
lines = []


def emit(record):
    line = json.dumps(record)
    lines.append(line)
    print(line, flush=True)
    if args.output:
        args.output.write_text("\n".join(lines) + "\n")


def link(binary, source, wraps=()):
    subprocess.run([*shlex.split(config["compiler"]), *shlex.split(config["flags"]), source, *objects,
                    *shlex.split(config["libraries"]), *(f"-Wl,--wrap={w}" for w in wraps),
                    "-o", binary], cwd=ROOT / "src", check=True)


def spread(values):
    return f"median {statistics.median(values):.1f}, min {min(values):.1f}, max {max(values):.1f}"


with tempfile.TemporaryDirectory() as build, \
        tempfile.TemporaryDirectory(prefix="listi-bench-", dir=args.volume.resolve()) as work:
    build, work = Path(build), Path(work)
    probe, listing = build / "native", build / "directory-scaling"
    link(probe, ROOT / "tests/performance/native.cpp", WRAPS)
    link(listing, ROOT / "tests/directory-scaling.cpp")
    subprocess.run([probe, "make", work, str(args.files), str(args.large_mib)], check=True)
    emit({"record": "environment", "machine": args.machine, "uname": list(platform.uname()),
          "volume": subprocess.check_output(["df", str(work)], text=True),
          "cp": subprocess.check_output(["cp", "--version"], text=True).splitlines()[0],
          "flags": config["flags"], "files": args.files, "large_mib": args.large_mib})

    # Listing first: later copy rounds leave unrelated data in the cache.
    first, total = [], []
    for repetition in range(args.listing_repetitions):
        subprocess.run(["sync"], check=True)
        output = subprocess.check_output([listing, work / "small", str(args.files), "0", "1"], text=True)
        row = dict(item.split("=") for item in output.split())
        first.append(float(row["first_ms"]))
        total.append(float(row["total_ms"]))
        emit({"record": "listing", "repetition": repetition, **row})

    results = {}
    modes = ["cp", "queue", "engine"]
    for dataset in ["small", "large"]:
        for repetition in range(args.repetitions):
            for mode in modes if repetition % 2 == 0 else modes[::-1]:
                if mode == "engine" and repetition >= args.engine_repetitions:
                    continue
                destination, settings = work / "destination", work / "settings"
                for folder in (destination, settings):
                    shutil.rmtree(folder, ignore_errors=True)
                    folder.mkdir()
                subprocess.run(["sync"], check=True)
                time.sleep(2)
                done = subprocess.run([probe, mode, work / dataset, destination, settings],
                                      stdout=subprocess.PIPE, text=True)
                if done.returncode:
                    raise SystemExit(f"{mode} {dataset} failed: {done.stdout}")
                row = json.loads(done.stdout)
                results.setdefault((dataset, mode), []).append(row)
                emit({"record": "copy", "dataset": dataset, "mode": mode, "repetition": repetition, **row})

    print("\nSummary (milliseconds)")
    print(f"listing first rows: {spread(first)}; target < 200")
    print(f"listing complete:   {spread(total)}")
    for (dataset, mode), rows in results.items():
        cp = results[dataset, "cp"]
        failures = max(sum(row[k] for k in ("missing", "extra", "content_differs", "attributes_differ",
                                            "mode_differs", "mtime_differs")) for row in rows)
        for label, value in (("return", lambda r: r["wall_ms"]),
                             ("with sync", lambda r: r["wall_ms"] + r["sync_ms"])):
            values = [value(r) for r in rows]
            ratio = statistics.median(values) / statistics.median([value(r) for r in cp])
            paired = [value(r) / value(c) for r, c in zip(rows, cp)]
            print(f"{dataset:5} {mode:6} {label:9}: {spread(values)}; {ratio:.2f}x cp "
                  f"(per round {min(paired):.2f}-{max(paired):.2f}); worst read-back mismatches {failures}")
