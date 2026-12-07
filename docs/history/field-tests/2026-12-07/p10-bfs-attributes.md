# Read-only BFS attribute inspection

Private installed Haiku candidate b5e18341aa2068dd passed. Files → Properties showed the name, type, exact length and preview without entering edit mode. A 131,077-byte binary attribute showed a read-only 32-byte prefix. Selecting another file with the same basename in a different directory displayed its own text, integer and binary values.

Independent before/after file and attribute inventories matched. Both native suites and 62 self-checks passed. This was not a slow-disk benchmark or a public release test.
