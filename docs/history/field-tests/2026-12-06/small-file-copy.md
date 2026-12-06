# Copying 1,024 small files on Haiku

Installed Listi 0.38.2-1, source ab778d0bfa51cfb5, on Haiku R1 beta6 x86_64. The installed executable matched the preceding linked-panel test. This measures the candidate, not the public release.

In one VM, Tracker, Listi, Listi and Tracker each copied the same warm BFS folder (686,752 bytes) into a separate empty folder via Select All, Copy and Paste. All four runs selected 1,024 files and produced 1,024 independent copies with the expected names, sizes and SHA-256 hashes. The originals were unchanged in the recorded content and metadata checks.

From Copy to the complete destination name list, Tracker took 16.79 and 16.00 seconds; Listi took 267.98 and 252.33 seconds. This includes navigation and UI polling, not subsequent content verification. Listi took 15.9 times as long on average for this task. Two runs per application do not establish a general throughput ratio or identify the cause.
