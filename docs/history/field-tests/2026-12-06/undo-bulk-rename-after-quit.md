# Undo a bulk rename after quitting Listi

Installed private Haiku candidate aa1d3fc39dc66120, HPKG SHA-256 a73e9b0a48f5683b7e2533accd00aac16b85aa75d74770767ac8dd27fe5ec25f. Not a released feature.

Four Listi processes shared one installation on the same boot. Reopening did not move files. An occupied original name blocked both inverse renames; after the claimant was parked, the same Undo restored both files with their bytes and metadata. Redo succeeded. A replaced source blocked the entire inverse, and a damaged saved record offered neither Undo nor Redo. The control file and parked claimant stayed unchanged.

Suite exit 0; all 42 protected backing files unchanged. Scope: one verified inverse on fixed boot BFS after clean application exit, not crash recovery, OS reboot or general undo history.
