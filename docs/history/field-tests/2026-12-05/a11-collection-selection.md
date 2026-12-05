# Remembering a selection in a named collection — 2026-12-05

Installed build 635e260e2bb7ab1a lost its selection on normal Quit. In 79394afc16779bbf, **Remember selection** restored two identically named files by identity after the collection order changed. Coast and Plain moved from rows 1 and 3 to rows 2 and 3; Ridge remained unselected after explicit reopening. The control collection, ordinary Files selection and all four originals were unchanged.

Four native tests and 62 self-checks passed. This verifies explicit selection recall, not automatic tab reopening or parity with a competing file manager.
