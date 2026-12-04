# A12: Rescanning a changed duplicate

Installed Listi 0.38.2-1 (18caf18164e7), Haiku. The first SHA-256 scan grouped two identical nine-byte files. An external writer changed one byte in the second file without changing its length. Pressing Scan again in the same window returned zero groups and reported no skipped files.

Independent readback confirmed both original inodes and lengths, the unchanged first file, and exactly the intended change to the second. This tests an edit between scans, not a concurrent edit or a deletion.
