# Correcting a bulk rename after a late collision

Installed Haiku guest, private candidate a4940c1a53f7a934 (not a release). Apply rejected the late collision without changing any file. Both original rows stayed selected in descending panel order, but reopening Bulk rename lost the proposed names. Pasting the same column again restored the plan; changing only the blocked row enabled Apply.

The second Apply put the original bytes and attributes of zulu.txt in north.txt and alpha.txt in south-fixed.txt. The late occupant south.txt and unselected keep.txt retained their inodes and contents; no extra paths remained. The disk snapshots showed no change during correction. Evidence: a04-korriger-og-proev/qa/{refusal-verdict.log,success-verdict.log,suite-exit} (exit 0).
