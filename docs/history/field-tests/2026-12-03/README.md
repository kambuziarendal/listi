# Listi candidate test results · December 3, 2026

These are automated tests of development candidates, not a qualification of a
downloadable release. The Haiku results below used installed test packages in a
VM; the byte-offset test used a Linux command-line tool. Neither is a physical
hardware test. This report was compiled with AI assistance from test measurements
and readbacks.

## Resuming one partially copied file — Linux host

Candidate: `533852be77d0882e53d666b41672894420409cc8`. One process saved a
prefix of a 2 MiB regular file. A new process validated that prefix and finished
the copy. Each output was byte-identical to the fixture.

| Saved before restart | Payload bytes written after restart | Bytes read for verification after restart |
| --- | ---: | ---: |
| 25% | 1,572,864 | 5,242,880 |
| 50% | 1,048,576 | 6,291,456 |
| 75% | 524,288 | 7,340,032 |

The reads cover both prefixes and both complete files. At 50%, a separate
write trace recorded 16 consecutive 65,536-byte writes starting at offset
1,048,576: none touched the saved prefix. The counts exclude the first process
and the test driver's independent readback.

- A change to the source beyond the checkpoint, or to the partial file inside
  the prefix, was rejected even with the same size and restored modification time.
- An occupied destination was not overwritten. After the obstruction was
  removed, the original checkpoint still worked. Replaying it after success
  was rejected.
- This test did not exercise Listi's Haiku copy queue, BFS attributes, power
  loss or recovery from a second interruption while writing the remaining bytes.

## Installed Haiku candidate results

Each row names the candidate that was actually tested. Passing one user workflow
does not imply the whole candidate passed qualification.

| Workflow | Candidate | Observed outcome |
| --- | --- | --- |
| Resume from a saved job after restarting Listi | `ba135d5` | Of five files, only D and E were copied by the new job (8,192 bytes). A was not recopied, B was not overwritten and the changed C was omitted. |
| Find a pending copy decision from a second window | `326dda1` | Closing the second window left the decision pending in its owner. Choosing **Skip** there continued the copy and produced one report. |
| Undo a File Board status drag | `0477703` | Undo restored the original attribute value or removed the newly added field. It refused to overwrite a later edit or act on a replacement file. |
| Review project copies before confirming | `40932bd` | Cancel wrote nothing. Confirm created only the new file and the changed file's `.incoming` copy. A later three-file stale plan copied zero files; originals were preserved. |
| Identify changes on either side of a folder comparison | `2384b57` | After restart, a saved SHA-256 baseline identified a two-sided conflict despite unchanged sizes and modification times. The readback found no changes to the compared files. All 56 folder-compare checks passed. |
| Use content search results as a file selection | `f0369e2` | A literal match spanning a 64 KiB boundary appeared in the results. Refresh dropped a stale match; ordinary copy delivered only the remaining selection. The full native `file-search` test timed out after 90 seconds at a BFS size filter. |
| Reuse a bulk-rename recipe after restart | `b3ec2c4` | A name collision blocked Apply. Once cleared, exactly two selected files in the new folder were renamed; file contents and the original batch were unchanged. |
| Resume selected files across two report pages | `fd0bd25` | Of 54 original files, only the two selected rows were copied, in one job. A destination occupied after preview blocked the whole confirmation without overwriting it. All 62 self-tests passed on this candidate. |
| Recover after a process crash before the final copy report | `dc1387d` | Both GUI cases (published file and conflict) resumed only D. Independent readback found the same nodes and bytes for A, any visible B, untouched originals and the original journal. The native `copy-report-history` test timed out at 90 seconds; full qualification remains open. |

### Single-file recovery integration — Linux host only

On candidate `f70a072`, separate processes recovered a 2 MiB fixture after interruption at 25%, 50% and 75%. With explicit confirmation, recovery wrote only the remaining 1.5, 1 or 0.5 MiB to the partial file, respectively. Verification read 5.5, 6.5 or 7.5 MiB. Changed source or partial data was rejected, and an occupied destination was preserved.

The fixture exercises production journal and checkpoint code, not the Haiku GUI or normal copy job. The native path targets single files of at least 8 MiB on fixed local BFS volumes and additionally writes the complete verified file at publication. Native build, GUI recovery and BFS metadata remain unverified.

### Queue local copies by destination volume — Linux host only

On candidate `6436721`, a harness using the production scheduler passed 100/100 runs. A copy waiting for the same volume produced no output when cancelled. A copy to a different volume finished while the first volume was busy; after release, the surviving same-volume job completed with matching bytes. This covers ordinary local Copy within one process, not retries, moves or network jobs. Native Haiku compilation and installed multiwindow behavior remain unverified.

### Retry a local copy on a busy volume — Linux host only

On candidate `04b37ee`, a retry waited behind ordinary Copy to the same volume. In 30/30 host runs, cancelling while waiting created no file. After release, the retry checks rejected a changed source or replaced parent, preserved a newly occupied name, and allowed an unchanged source to be copied byte for byte. The harness used the production scheduler and retry checks with host-side exclusive copying; it did not exercise installed Haiku, native publication or the receipt UI.

### Confirmed partial-copy resume shares the destination queue

Candidate: bab3df67b069b3aec4b33cb4ccdc91dc84c0fd2c. A Linux host probe passed six scenarios ten times each. Cancelling while waiting preserved both the partial file and its journal. After waiting, resume rejected a changed source, partial file or parent directory and preserved a newly occupied target. An unchanged job finished byte-identically and removed its recovery data. The probe used host substitutes for identity checks and exclusive publication; the Haiku GUI and native BFS publication remain untested.

### Live volume jobs across windows — a92eaf1

100/100 Linux host runs passed with the destination scheduler and modeled window snapshots. Jobs with identical local IDs resolved to their respective owners; selection survived dispatch and stale selections were rejected after owner removal. Five application translation units passed host syntax checks against Haiku headers. Native window navigation, rendering and installed-package behavior remain untested.

### Continue local copies in Operations — 2702c65

Linux host: 100/100 modeled close-and-restore runs passed. Active and queued copies retained their job IDs, conflict response and receipts when the browser was hidden. Whole-app quit remains blocked during work. Syntax checks against Haiku headers passed; native window focus, last-browser close and receipt rendering were not exercised on Haiku.

### Waiting copy priority (00fb446)

Linux host: 100/100 queue tests passed. Promoting a waiting copy or retry preserved the other jobs’ order and did not interrupt active work. An independent volume could still dispatch while the promoted destination was busy. Syntax checks against Haiku headers passed; installed UI behavior and file I/O were not tested.

### Reconnected backup disk shares the destination queue (15aa552)

On Linux, both host probes passed in 100/100 paired runs. With a simulated disk roster, a deferred copy waited behind an ordinary copy on the verified returning volume. Cancellation, a missing disk or a swapped disk left no destination file; after valid admission the output matched the source byte for byte. Physical reconnect, native staged copying and installed Haiku queue rendering were not tested.

### Interrupted copy: space check before resuming (454ec11)

Three Linux host trials with simulated free-space readings passed. When available space fell while queued or during verification, or could not be measured, the partial file and journal remained unchanged. One byte below the required space was rejected; retrying at the exact threshold produced a byte-identical destination. The estimate includes both the remaining bytes and space for publishing the complete file. Native dialog rendering and actual allocation on Haiku BFS were not tested.

### Ordinary copy: space for staging and publication

Candidate `2f05cab`. For one regular file of at least 8 MiB between fixed local BFS volumes, with an unused destination name, the preview counts both the stage and final file. The worker checks again after queue admission. On Linux with simulated free-space readings, the preview handled exact fit, shortage and unknown space without writing. The queue fixture passed 50/50 runs: refusal left no stage, journal or target; retry with sufficient space produced matching bytes. The existing Linux resume regression passed. Native Haiku UI, BFS allocation and end-to-end copying were not tested.

### Copy preview: distinguish copying an entry onto itself

Candidate `7ba8644`. The read-only preview now distinguishes an ordinary name conflict from selecting the same file as both source and destination. Linux host tests passed for identical folders, hard-link aliases, ordinary conflicts, unused names, symlinks and stale selections; destination names and content remained unchanged. The previous candidate failed the new same-folder check. Native Haiku UI and BFS/FAT behavior were not tested.

### Recursive folder copy preview

At `8135827adbf7aec9924620ac4f5b39786471d136`, a Linux host adapter verified that the preview warns before copying a directory into itself or a descendant, including through a destination alias. A similarly named sibling did not trigger the warning, and previewing left the fixture unchanged. The prior revision failed the new warning check. Native Haiku UI and installed-package behavior remain untested.
