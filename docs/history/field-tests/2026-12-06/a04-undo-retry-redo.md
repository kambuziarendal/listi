# Bulk rename: retry a refused Undo, then Redo
Private Haiku GUI candidate 9b752f78bdc4c78a, not a release. Two renames succeeded; an independent file then occupied one original name. Undo refused both rows without changing disk state and stayed available. After moving only the claimant aside, the same Undo restored both originals and Redo restored both renamed files. Reopened directory snapshots matched expected names, hashes, typed attributes, timestamps, permissions and ownership; the claimant and guard remained intact.

Evidence: a04-angre-nytt-forsok/qa/verdict.log, four job receipts, menu captures and suite-exit 0. Guest 35269 returned with all 42 protected layers unchanged.
