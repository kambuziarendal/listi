# Descriptor pressure during copy (Haiku)
With a limit of 32 descriptors on local BFS, reference 1064ba44 used 30 slots before a competing dup and admitted it. Candidate 0fc6fe51 used all 32: releasing journal descriptors on retry recovered the staging-file open but not the earlier competing dup. Both retained the original and readable Writing journal without publication. Reject reactive release; this process test did not measure copy time.

## Empty working set preview (Linux)
Against c334fa61, private patch 7c47e06c distinguished no selection from a selected set with no readable windows. The host harness kept Open disabled for both and enabled for one readable window. Haiku-header syntax passed; storage and GUI untested.
