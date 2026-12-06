# NUL-delimited paths and split-panel copy measurements

On Linux, the private stdin patch e24d58f8b4ca (base c334fa61 plus the prior path-panel patches) preserved both resolved paths from a real NUL-delimited pipe, including embedded LF and trailing CR. A missing final delimiter was rejected; line mode still passed. Message delivery was simulated: no native panel opening or release is claimed.

Separately, in nine uninstrumented Haiku guest runs in the ordinary split-panel workflow, median copy-to-verified-bytes was 50.748 s for private reference 1064ba44, 47.802 s for candidate 9937593f and 14.562 s for Tracker. The candidate was faster in two of three pairs, not all three. Separate diagnostics in that layout counted 27 vs 28 destination scans and 14,209 vs 16,187 entries read: fewer name-cell draws (956 vs 853) did not mean less scanning. These are workflow-specific observations, not a general speedup.
