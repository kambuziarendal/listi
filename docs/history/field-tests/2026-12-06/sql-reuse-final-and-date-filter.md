# SQL reuse: final paired series (Haiku guest)
All 18 GUI copies preserved 1,024 names, contents and originals. Candidate b8a26bbb won three of six pairs against 9aec647c; median paired saving was −0.230 s. Separate medians were 41.426 s (reference), 40.450 s (candidate) and 12.521 s (Tracker). Retain the reference: fewer prepares did not yield a consistent speedup. Interruption and collision checks passed.

## Date filter (Linux host)
At c334fa61 the modification-date filter included both occurrences of 02:30 on 2026-10-25 in Europe/Oslo and both day boundaries, excluding the adjacent seconds outside that date. Six real file timestamps; not an installed GUI test.
