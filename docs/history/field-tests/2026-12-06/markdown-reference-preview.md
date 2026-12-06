# Checking Markdown references before a bulk rename

Linux host check on c334fa61 after the M3U8 patch; incremental patch SHA-256 prefix 6bc5cbce91a7. On the same five pasted definitions the playlist check matched none. The Markdown check identified both proposed renames, including a fragment and a filename containing a space. It reported the external URL and other-directory path as unchecked; the unchanged local name did not match.

This checks names in definitions, not whether the document uses them. It rewrites nothing. The Haiku build, clipboard and dialog were not tested.
