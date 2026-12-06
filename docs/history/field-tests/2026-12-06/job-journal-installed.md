# Installed job-journal comparison

On one Haiku guest, private build 2b545b1fbfccf212 copied 1,024 small files faster than baseline c334fa61 in all four paired comparisons. From Copy to independently verified destination bytes, median times were 54.551 s (candidate), 61.867 s (baseline) and 14.482 s (Tracker). Each median covers only two runs. The candidate saved 11.8% against baseline but took 3.77 times as long as Tracker. Name-only measurements showed a smaller 5.2% improvement with overlapping ranges.

All twelve timed destinations matched the independent manifest. Interruption left five confirmed entries, one uncertain and 94 untouched, without automatic replay. Rollback on a failed handoff was verified in the native engine; external injection did not reproduce that failure through the GUI. No physical power-loss test was performed.

Keep the candidate private for comparison. This does not replace the baseline or qualify a release.
