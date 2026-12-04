# First byte difference in a selected file pair

Linux host probe, 2026-12-04. Baseline 936a59d rejected binary input in text inspection and offered no byte comparison. Candidate c790e4b reports the first differing zero-based offset and the byte on each side, including end of file.

Passed: embedded NUL and high bytes, equal and empty files, both EOF directions, the 256 KiB per-file boundary, cancellation, stale files and replaced roots. Inputs remained unchanged and the existing UTF-8 line comparison retained its context. Haiku-header syntax checks passed; the native GUI and installed Haiku package were not run.
