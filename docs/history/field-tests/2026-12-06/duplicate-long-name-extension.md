# Duplicate: long-name fallback preserves the extension

Linux host, private patch c30f058f62def4974bbed3b8656da0cc8bc786d1aede5f97f539f606ed15a90a against c334fa61. On disk, the production name suggestion for a 254-byte PDF changed from Copy 1 to Copy 1.pdf. With that name occupied it returned Copy 2.pdf. An oversized extension still fell back to Copy 1; draft.pdf still produced draft copy.pdf. Name suggestion only: no GUI action, content copy, installed Haiku test or release.
