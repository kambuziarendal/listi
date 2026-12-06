# Checksum manifest entry counts

Linux host, Listi 0.38.2-1 at c334fa61 with private patch ff12fee5. SHA-256 and SFV verification rejected declared/read counts of 3/1, 1/2 and 2/0 without partial results. The patched messages report both counts rather than calling every mismatch incomplete. A comment-only SFV without a declaration now reports no checksum entries. At 2/2 both files still matched. No Haiku GUI test or release.
