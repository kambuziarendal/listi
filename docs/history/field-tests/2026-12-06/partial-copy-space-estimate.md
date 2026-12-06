# Partial-copy review: available-space estimate

Linux host check, private patch 91290880e3f2 against c334fa61. With 141 blocks required including allocation allowances and reserve, and 138 available, the review text reported a shortfall of 12,288 bytes. The previous text only reported insufficient space. Exact fit remained acceptable; unknown and overflowing estimates did not produce a spurious byte count.

The test exercised capacity logic and dialog text with synthetic block counts. It did not run the Haiku dialog, measure a real volume or resume a copy. The shortfall is an estimate, not a guarantee.
