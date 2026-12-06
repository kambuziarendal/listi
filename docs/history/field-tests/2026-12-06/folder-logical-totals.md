# Folder ranking with shared files (Linux host)

On base c334fa61, the Properties breakdown attributed 11 bytes to A and 6 to B. In the host fixture both folders referenced the same 11-byte file; B also contained 6 independent bytes. With private patch 5bc6fad93799, the ranking by each folder's own logical contents showed B = 17 and A = 11. Two aliases inside B counted once. The parent remained 17: sibling totals overlap and must not be added.

An empty folder ranked at zero; an unreadable folder had an unknown total. This tests the calculation behind Properties → Calculate folder size → Show breakdown, not Details-column sorting. No Haiku build or visible GUI result is claimed.
