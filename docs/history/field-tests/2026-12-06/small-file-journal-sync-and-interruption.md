# Small-file copying: journal sync and recovery after interruption

Does one fewer file sync when opening a recovery-journal segment speed up an ordinary copy? On local Haiku BFS, the private trial (`737e2caf4497e273`) wrote the segment header and its first intent record before a single file sync. The reference (`1064ba44c7061507`) synced them separately. Both kept the directory sync and the remaining recovery steps. Neither build is a release.

## GUI timing: Copy to verified content

In one automated Haiku VM, use the normal **Copy** and **Paste** commands with 1,024 regular files, cycling through sizes of 0, 37, 251, 1,024 and 2,048 bytes (686,752 bytes total). Start each run with the same warm source and a fresh empty destination on BFS. Start the clock at **Copy**. Stop at the first independent read that matches the exact name set, sizes and SHA-256 digests of all files. Include that read in the time; neither an idle queue nor a window showing 1,024 rows proves the contents are correct.

With R = reference, C = trial and T = Tracker, the first series used T/R/C, T/C/R, R/T/C. The repeat used C/R/T, R/C/T, C/T/R, reversing the Listi order within each pair. Keep profiling out of both series. Times are seconds.

| Program | First series, median | Reversed series, median | All six, median (min to max) |
| --- | ---: | ---: | ---: |
| Listi reference | 45.668 | 46.795 | 46.231 (43.877 to 50.774) |
| Listi trial | 43.994 | 46.387 | 45.303 (43.328 to 47.851) |
| Tracker | 13.356 | 13.252 | 13.304 (11.754 to 15.151) |

The trial was quicker in five of six pairs, but 1.511 s slower in the other. Its pooled median was 0.93 s below the reference and 32.0 s above Tracker. All 18 runs passed independent checks of names, bytes, distinct destination nodes and unchanged originals. All 12 Listi reports from these timed runs were reopened and checked.

In a separate six-pair test of journal initialization alone, 13 new segments needed 13 file syncs instead of 26, with 13 directory syncs in both cases. The median saving for **all 13 segments together** was 0.0264 s. In two instrumented reference runs, the copy worker spent about 12.4 s off CPU inside journal-file sync calls. This does not measure physical disk time. The isolated saving does not explain the GUI median difference. Do not adopt the trial as a demonstrated one-second improvement.

## Process interruption: a partial file with its final name

Use three disposable source files. Let the first finish. Terminate Listi while it is writing the second file (8 MiB) to its reserved final name, leaving the third unstarted. Before and after reopening Listi, check the original files, the partial destination, the named staging file and the saved job state.

In the uninstrumented trial, 128 KiB of the second file had reached its final name. This was the exact source prefix; the staging file still contained the complete 8 MiB with the expected digest. The job recorded **one confirmed, one uncertain, one untouched**. Reopening did not replay the copy or change the files, journal or plan rows. This tests abrupt process termination, not power loss, and does not test Tracker's recovery.

See the [reusable journal baseline](small-file-reusable-journal.md) and the [previous GUI and engine measurements](small-file-incremental-entries.md).
