# Archive an old download and verify the folder totals

Installed private Haiku candidate d95a979edf823fd9, not a public release. Properties identified Masters.bin as the largest file. Selecting it and confirming the move to Archive completed one move without error. Recalculating Downloads reduced its logical size from 64,915 to 4,912 bytes; the entire 60,003-byte difference was in the age group of at least 365 days. This was a same-volume move, not reclaimed disk space.

An independent reread of five files and one symlink found only the selected path changed. The moved file retained its inode, digest and metadata. Guest 35269 was returned with all 42 protected backing layers unchanged.
