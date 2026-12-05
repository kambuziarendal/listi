# Scheduled folder history after Listi exits

Installed Haiku build ea99b274c6e3d7c0 passed the first scheduled check without a product change. Earlier manual checks did not exercise this timer. With Listi closed but Haiku and its history helper running, the first deadline (60 seconds after activation) captured the 21-byte draft then on disk, not its intermediate version. The manifest and both stored objects were read before reopening Listi.

After reopening, Restore copy wrote the captured bytes to a separate inode. The newer 24-byte original remained intact, and the control copy matched its unchanged source. No manual trigger or clock adjustment was used. Later hourly checks, sleep, shutdown and competitor behavior were not tested.
