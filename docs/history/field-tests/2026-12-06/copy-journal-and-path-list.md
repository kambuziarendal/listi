# Small-file copy and path-list diagnostics

On Haiku, six matched runs per implementation copied 1,024 files to the correct names with verified bytes. Median times from Copy were 47.96 s (1064ba44), 43.77 s (b4ee90a0), and 12.97 s (Tracker). The candidate won all six pairs but remained 30.80 s behind Tracker. It also failed to open a temporary file under descriptor pressure where the reference succeeded. Keep the reference; the measured 4.19 s saving is not a shipped improvement. Collision and interruption checks passed. Tracker did not preserve all modification times.

Separately, seven before/after Linux cases on c334fa61 with private patch e9febbee showed that path-list import errors identified the offending source record even after an unresolved path. The 5,001st record was reported without losing the first 5,000 hits. The Haiku dialog was not tested.
