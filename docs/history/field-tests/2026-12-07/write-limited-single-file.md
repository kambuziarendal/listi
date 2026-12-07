# Copying one file to a write-limited disk

On private Haiku revision 28bca649905d1592, Listi and Tracker each copied the same 12 MiB file twice with a 2 MiB/s virtual disk write limit. Time until the entire destination was independently readable and byte-correct: Listi 11.840 and 11.812 s; Tracker 3.825 and 5.971 s. Explicit file sync returned at 12.489 and 12.292 s for Listi, 5.982 and 6.004 s for Tracker.

All four copies matched. The source and four existing controls were unchanged. Listi reported one completion and zero skips/errors each time. This compares two runs per application on one VM, not physical USB performance or a public release.
