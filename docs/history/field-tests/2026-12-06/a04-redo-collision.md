# Bulk rename: retry Redo after a target collision
Installed Haiku guest, private candidate 9b752f78bdc4c78a, not a public release. Apply and Undo each completed two rows. With north.txt claimed by another file, Redo reported zero completed and one error; neither row changed and Redo stayed available. Moving only the claimant aside let the same Redo complete both rows with zero errors. Undo was available again.

Independent disk checks matched names, bytes and metadata, including the claimant and an unselected witness. Four job receipts and six menu states checked; suite exit 0. No product change.
