# One Properties scan for folder size, age and empty folders

Linux host, base c334fa61b0646d9e; combined patch SHA-256 adfaac1fa1f3d2d44fa8979a32f8fa48e2626626ee11529c36ccf37f32511a61. This patch replaces the three individual candidates.

The same compiled scanner passed the three earlier fixtures. In a shared fixture, both old hard-link names appeared. Folder totals ranked B (7 bytes) above A (5), while their contributions to the parent were 2 and 5 bytes respectively. Only the empty folder appeared in the empty list; a hidden zero-byte file made its containing folder nonempty. After access was denied, the unreadable folder was unknown and the old/empty lists were withheld.

Patch application and byte comparison passed. No Haiku build or GUI interaction was tested.
