# Bulk rename: target claimed after preview

Private Haiku GUI build, source a4940c1a53f7a934 (not a release). After a valid two-row preview, a separate process created the second target. Apply remained enabled. The operation report recorded zero completed and one error, with both rows not processed.

Before/after disk inspection confirmed that both originals, the unrelated control and the newly created target retained their bytes, inodes and attributes. The first target remained absent. This covers a claim before Apply, not a collision during publication.
