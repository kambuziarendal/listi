# Selected file comparison: installed Haiku test blocked

Candidate: 18caf18164e7db5f2f7523fa4b6f18b18547febc. On the existing Haiku guest, a read-only BFS check reported 4,638 blocks that could be freed, despite exit status zero. Testing stopped before building or installing the candidate. File selection, menu invocation and the first differing byte remain unverified in the installed application; this is not an observed Listi failure.

The original application and package hashes were unchanged. No filesystem repair was attempted; the guest shut down normally. The cause of the filesystem discrepancy is unknown.

## Follow-up: BFS repair

After verifying a cold recovery copy, a second read-only scan of the same boot
volume reproduced the finding: 4,638 blocks could be freed. The Haiku repair
tool was then run on that volume. A separate read-only scan checked 244,856
nodes and reported zero blocks that could be freed, zero missing allocations
and zero double allocations. This cleared the filesystem preflight; it does
not establish why the inconsistency occurred or verify the Listi menu action.
