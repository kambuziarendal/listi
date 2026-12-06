# Single-write diagnostic versus Tracker

On the same Haiku guest, three interleaved runs per variant copied 1,024 files. Median time from Copy to correct names and bytes: reference 1064ba44 44.827 s, private single-write diagnostic 20.007 s, Tracker 12.276 s. All nine runs preserved source contents and produced independent destination files. Diagnostic binary SHA-256: 7004a83202935e1cd230093db8aa57b156a78170be1dcd7caa43d2214db02193.

Killing the diagnostic at 262,144 of 8,388,608 bytes left a partial destination and no complete staging file for recovery. This was not a power-loss test or a shippable speedup. The diagnostic spent a median 6.013 s in per-file Begin and Confirm transactions; that is measured cost, not predicted savings.
