# Small-file copy on Haiku BFS — 2026-12-06

In alternating warm-source runs, installed Listi candidate c334fa61b0646d9e took 64.250 and 60.858 seconds from Copy to the complete set of destination names. Tracker took 17.341 and 17.944 seconds on the same 1,024-file, 686,752-byte fixture. Listi averaged 62.554 seconds versus 17.643 for Tracker: 3.55 times as long, down from 151.569 seconds for the previous Listi baseline (082340ac8d4d1de2). The intermediate candidate d5fecffd504b2d71 averaged 67.768 seconds.

Post-run checks confirmed matching names and bytes, distinct destination files and unchanged sources. A forced application exit left five confirmed files, one uncertain and 94 unprocessed; restart did not silently replay them. Skip preserved an existing destination. Visible names do not prove durability; these were not cold-cache or power-loss tests. Tracker parity was not reached.
