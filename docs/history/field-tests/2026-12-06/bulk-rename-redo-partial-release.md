# Bulk rename: retry after releasing one of two occupied names

On private Haiku candidate ec507eefa229bcdf, the same two-file Redo was tried three times in one window. With both destinations occupied, neither file changed. After one destination was freed, Redo still changed nothing and identified only the remaining collision. After both were freed, Redo completed both renames with the expected contents and metadata and enabled Undo. Both competing files and the control file were preserved.

The suite exited 0; all 42 protected base layers were unchanged after handback. This tests the installed private candidate, not a public release.
