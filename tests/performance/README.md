# Optional native copy benchmark

On Haiku, build each exact source tree first (same compiler, release flags and
configuration). Run this driver outside CI on a dedicated test volume with
no user data. COMMIT is an operator-supplied SHA, not a source attestation:
verify source manifests and build identities independently.

    python3 tests/performance/bench.py --volume /boot/home \
      --machine 'QEMU KVM, 2 vCPU, 2048 MiB, IDE qcow2' \
      --build BASE_SHA /boot/home/baseline --build CANDIDATE_SHA /boot/home/candidate \
      --dataset small --mode fresh --mode overwrite > timing.jsonl

The driver links the same probe against each tree's release objects, as in
the original 32-file timing. No production instrumentation is enabled.
Run without dataset/mode options for the whole matrix (one file, 32 × 4 KiB,
256 × 64 B, nested tree, 8 MiB file, all fresh/overwrite/cancel). Default:
ten repetitions per case, reversing build order on alternate rounds.
Fixture preparation, linking, verification and cleanup are outside the timed
interval. Every run uses a new synthetic tree in the selected folder, on the
same volume for both source and destination. The source is warm; neither
guest nor host caches are dropped. Successful output is read back.

Each JSON line includes wall and process CPU time, build flags, filesystem,
machine label, hrev and linker-wrapped calls from the operation thread.
Journal bytes count successful writes to the record temp FD. Directory fsync
times include inventory and destination directories. renameat does not count
BEntry::MoveTo internals or external library calls. Timings do not attribute
all time outside the measured calls to metadata. Counters are not a system
tracer and do not include worker subprocesses. Temporary-space high-water
marks, physical cache durability, NAS transfers and GUI timing are not
measured. No timing is a correctness pass threshold.

# Copy and listing benchmark against `cp -a`

`native.py` compares Listi with GNU `cp -a` and times the first rows of a large
folder. Build the release tree on Haiku first, then run from the source root,
naming a folder on a BFS volume you can write test data to:

    make
    python3 tests/performance/native.py --volume /MyTestVolume \
      --machine 'describe the computer or VM and its disk' --output timing.jsonl

It needs about 1.5 GiB of free space with the default 10,000 files of 4 KiB and
one 512 MiB file, each with three BFS attributes. All test data, job reports
and recovery journals go to a temporary folder on that volume, which is removed
afterwards. It opens real windows, so run it in a desktop session and leave the
computer otherwise idle. Expect a long run: copying the small files takes many
minutes per round.

Modes:

- `queue` submits a copy job to `OperationQueue`, the class behind the window's
  copy commands, so the job runs through `Listi::Run` with receipt capture and
  the copy plan journal. Timing runs from submission to the job's completion event.
- `cp` spawns `cp -a`. Its time includes process start.
- `engine` calls `Listi::Run` without the queue's hooks. It is a diagnostic for
  separating queue overhead, and runs only in the first rounds
  (`--engine-repetitions`).

Mode order reverses on alternate rounds. Before each timed copy the driver
removes the previous destination, reads the whole source to warm the cache,
calls `sync` and waits two seconds. Each result gives the time to return and a
separate `sync` time: `cp` does not call `fsync`, whereas Listi does, so compare
both. Afterwards every file is read back and compared by name, content, BFS
attributes (name, type, bytes), mode and modification time (whole seconds).
A mismatch in a Listi copy stops the run.

The Listi records also count calls made by Listi's own object files (`fsync` by
target, reads, writes, attribute access, SHA-256) and the time spent in them.
They are not a system tracer; time outside these calls is not attributed.

Listing uses `tests/directory-scaling.cpp` with the default list view and icons
on, from navigation to the first drawn batch, with a warm cache.

The test window discards per-file progress messages that the main window would
draw, and Tracker is not measured. Results from a virtual machine depend on how
it emulates disk flushes; report the setup and do not treat them as hardware
figures. This is not a pass/fail test and is not part of CI.
