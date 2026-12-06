# One-sided filter after baseline reload

Linux host, base c334fa61, patch SHA-256 prefix 6fc68cafe4f8. One process saved a baseline for four identical file pairs. After edits, a fresh process displayed only a (left changed) and b (right changed), excluding c (both changed) and d (unchanged). Reversing the roots reversed both labels without changing the baseline file checksum.

The production comparison and row selection functions ran with host storage adapters. The window passed a Haiku-header syntax check; native persistence and GUI interaction remain untested.
