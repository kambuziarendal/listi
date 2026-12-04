# Previously paired file missing on one side

On Linux, a full local SHA-256 comparison loaded a saved baseline from 82555cb. Before the change, a surviving source was offered for copying. Candidate 42c2ee4 instead identified the missing side and required review in both directions, without changing files or treating an incomplete inventory as proof of absence.

The surviving file's contents were not verified by the history result. This exercised application logic with host settings bindings, not an installed Haiku GUI.
