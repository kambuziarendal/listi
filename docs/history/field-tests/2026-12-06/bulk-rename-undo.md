# Undo after renaming from a pasted list

Private Haiku build 9b752f78bdc4c78a, not a released version. With both original names free, Undo restored both files (2 completed, 0 errors). Independent disk reads confirmed contents, typed BFS attributes, mode, ownership and timestamps; the unselected control was unchanged.

When a separate writer occupied the second original name before Undo, the job reported 0 completed and 1 error. All four directory entries remained unchanged: no partial restoration or overwrite. Undo remained available; retry after releasing the name and Redo were not exercised. Evidence: a04-angre-etter-omdoping/qa/verdict.log and suite-exit (0).
