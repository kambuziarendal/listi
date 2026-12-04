# Inspecting the first text difference

Linux host trial: baseline 0fbd8f8 reported sizes only. Candidate 936a59d showed the first differing line and surrounding context for a selected local file pair. The fixture distinguished end of file from a missing final newline and verified both inputs remained unchanged.

The 256 KiB per-file boundary, invalid text, cancellation, and stale paths or revisions before and during inspection were tested. No stale text was displayed. The Haiku window and native regression passed header syntax checks only; the interface was not run on installed Haiku.
