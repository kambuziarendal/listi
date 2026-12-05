# A03: Reusing a local content index after Quit — 2026-12-05

Installed Listi build `03cd169f3f0018d4` matched the candidate binary. With content search and the optional index selected, a cold search indexed three local BFS text files. After Quit and relaunch, the same query found both matching files without reindexing. A different query found only the control file and ruled out two files without reindexing.

An external edit replaced a term without changing file size, inode or mtime. The next search reindexed one file: the old term matched only the untouched copy and the new term only the edited file. Candidate matches are checked against file bytes.

This narrows the A03 persistent-index gap for small local files. It is not a speed benchmark, document extraction test, background watcher test or competitor comparison. Three native tests and 62 self-test checks passed.
