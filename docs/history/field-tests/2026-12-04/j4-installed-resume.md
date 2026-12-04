# Interrupted copy: installed Haiku trial

Listi 0.38.2 at 2f05cab was installed from a native x86_64 package. A normal Files menu copy of a 96 MiB file between two BFS volumes was interrupted by terminating the application after 24 MiB had been journaled.

After relaunch, the interrupted-operations review offered an explicit Verify and resume action. A destination created after the confirmation dialog opened was not replaced; the partial copy was preserved. After removing the obstruction and confirming again, Listi copied the remaining 72 MiB, read 456 MiB for verification and wrote 96 MiB for final publication. Bytes, SHA-256, typed BFS attributes, mode and modification time matched after remount. The source and unrelated destination file were intact.

This was a single virtual guest with a file-backed target, not physical-disk or power-loss testing. The original package was restored. Haiku entered its kernel debugger during guest shutdown after sync; the image tip passed an offline check, but no subsequent boot or guest filesystem check was performed.
