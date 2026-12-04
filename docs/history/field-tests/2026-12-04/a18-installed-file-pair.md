# Selected file comparison: installed Haiku test blocked

Candidate: 18caf18164e7db5f2f7523fa4b6f18b18547febc. On the existing Haiku guest, a read-only BFS check reported 4,638 blocks that could be freed, despite exit status zero. Testing stopped before building or installing the candidate. File selection, menu invocation and the first differing byte remain unverified in the installed application; this is not an observed Listi failure.

The original application and package hashes were unchanged. No filesystem repair was attempted; the guest shut down normally. The cause of the filesystem discrepancy is unknown.
