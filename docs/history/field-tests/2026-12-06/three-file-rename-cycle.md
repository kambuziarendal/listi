# Undo a three-file rename cycle after restarting Listi

Installed private Haiku candidate, revision 4a4642ec3fbccf82; not a public-release claim.

Applying the three-name rotation completed all three rows. Quitting Listi and reopening the folder did not change any file. Explicit Undo restored the original contents and metadata under each original name; Redo repeated the rotation. A fourth control file stayed unchanged.

After another actor moved the original mid.txt aside and created a replacement, Undo identified mid.txt and completed zero rows. Independent before/after reads matched for all five entries, including bytes and identities. Undo remained available. This test covers a clean application restart, not a crash during rename.
