# ODT body index reuse after relaunch — 2026-12-05

Installed Haiku build a8eb59410396f0fc searched five files using an index inherited from an older raw-byte search. The first query extracted three ODT bodies; after Quit and relaunch, the same query extracted only the possible match. Both searches found morning.odt and memo.txt, not the filename or metadata controls.

After an external edit preserving inode, size and mtime, the new word found morning.odt and the old word found only memo.txt. Four control files remained unchanged. This measures extraction calls, not elapsed time or performance relative to another file manager.
