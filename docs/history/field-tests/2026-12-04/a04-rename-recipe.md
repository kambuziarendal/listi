# Renaming a saved bulk rename recipe

Candidate 3ad2124 passed the Linux host test. A separate process reopened the renamed recipe with identical rules; the old name was absent. The other recipe, quick settings and selected file were unchanged. Occupied names and stale edits were rejected; concurrent renames had one winner.

The test used the real message store with a BMessage stand-in. Haiku header syntax passed; native UI, serialization and installed-package behavior were not tested.
