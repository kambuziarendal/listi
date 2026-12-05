# A09: Folder sorting after quitting and reopening Listi

On installed Haiku, the baseline (18caf181) reverted to name order after a normal quit, even when the user explicitly remembered a folder sorted by size. The locally built and installed candidate (source ID 1482e5c0e0ea5de6) restored the three files in ascending size order (9, 20, 31 bytes) when opened in a new process. A second folder independently retained descending name order. An older folder preference with no sort field remained unchanged.

All nine fixture files retained their contents, inode numbers and modification times. This test covers primary-window Details sorting by size and name, not custom attributes or secondary sort keys. The candidate has not been released.
