# A05: Rename, Undo and Redo in installed Listi

Passed for names and bytes on Haiku 35269, installed Listi 18caf181. Files > Rename changed draft.txt to final.txt; Undo restored draft.txt and Redo restored final.txt. Independent opens found exactly one filename and identical 20-byte content at every step. Rename retained the inode, but Undo and Redo each created a new inode. An unrelated guard file retained its inode and bytes. This is not proof of identity preservation or a competitor comparison.

All 42 original disk layers were read-only; temporary writes were discarded after QMP shutdown without ACPI. Chain metadata and gateway restart count were unchanged.
