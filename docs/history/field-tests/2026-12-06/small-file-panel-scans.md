# Full destination scans during small-file copy on Haiku BFS

A private timer experiment (9937593fbdae4ef7 against 1064ba44c7061507) waited for 250 ms of quiet, with a two-second ceiling. It retained full refresh on job completion. It did not change the journal, copy engine or collision policy.

For 1,024 files (686,752 bytes), normal one-window Copy to independently verified bytes took a median 50.748 s on the private reference, 47.802 s with the timer change and 14.562 s in Tracker (three uninstrumented runs each). The Listi ranges overlapped; the timer lost one pair. In a separate, instrumented one-window run it increased opened target scans from 27 to 28 and entries read from 14,209 to 16,187.

With a second window kept on the destination, instrumented target scans fell from 39 to 30 and entries read from 23,831 to 18,783. In two separate uninstrumented passive-window pairs the timer saved 2.982 and 3.063 s. Both pairs retained the improvement after the exact visible list was read twice without reopening the folder. A neutral second window did not show that improvement.

All 23 corpus runs passed independent name, byte, node and original-file checks. A separate copy overlapped external creation, removal and rename; the continuously visible panel preserved the keeper selection and owner focus, and showed exactly 131 paths, then 132 after a later external creation. The timer was not integrated; c334fa61 remains the product reference. No release.
