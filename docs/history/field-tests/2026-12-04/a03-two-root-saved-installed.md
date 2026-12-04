# A03: Reopen a named two-folder search

Passed on Haiku 35269 with installed Listi revision 18caf18164e7db5f2f7523fa4b6f18b18547febc. A user saved a name search for agenda with extension txt across two folders, closed Listi, replaced the matching files in both folders, and reopened Listi from a third folder containing decoys.

Selecting the named search restored both original folders and filters. Running Search examined six entries, skipped none and returned exactly the two replacement files, verified by reading the selected paths in the file list. No stale or third-folder matches appeared. An initial driver selection opened the wrong recipe; the successful run selected the visible named entry. This tests installed behavior, not comparative performance.
