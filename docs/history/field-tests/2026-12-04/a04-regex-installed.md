# A04: Regex capture groups in installed Bulk rename

Passed on installed Listi 18caf181, Haiku 35269. Literal mode made no changes; regex mode previewed draft-17.txt → 17-draft.txt and proof-83.txt → 83-proof.txt. Preview left both originals intact. After Apply both new names reopened with identical bytes but new BFS inodes; both old names were absent. The unselected matching file kept its name, inode and bytes. This tests user flow, not competitor performance.
