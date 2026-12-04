# Selected file comparison in installed Haiku

## Initial run: blocked before installation

Candidate: 18caf18164e7db5f2f7523fa4b6f18b18547febc. On the existing Haiku guest, a read-only BFS check reported 4,638 blocks that could be freed, despite exit status zero. Testing stopped before building or installing the candidate. File selection, menu invocation and the first differing byte were not verified in that run; no Listi failure was observed.

The original application and package hashes were unchanged. No filesystem repair was attempted; the guest shut down normally. The cause of the filesystem discrepancy is unknown.

## Follow-up: BFS repair

After verifying a cold recovery copy, a second read-only scan of the same boot
volume reproduced the finding: 4,638 blocks could be freed. The Haiku repair
tool was then run on that volume. A separate read-only scan checked 244,856
nodes and reported zero blocks that could be freed, zero missing allocations
and zero double allocations. This cleared the filesystem preflight; it does
not establish why the inconsistency occurred or verify the Listi menu action.

## Installed retest: passed

Candidate `18caf18164e7db5f2f7523fa4b6f18b18547febc` was built on Haiku
and installed from its HPKG. In the Files panel, two differently named files,
`A-before.txt` and `B-after.txt`, were selected in the same folder.
**View → Inspect selected file pair…** opened the inspector:

- The first text difference was on line 2: `Beta-old` versus `Beta-new`.
- The first byte difference was at offset 11 (zero-based): `0x6F` versus `0x6E`.
- After the inspector closed, both original rows were still selected. The files'
  contents, sizes, inode numbers and modification times were unchanged.

The original application and package were restored and verified by SHA-256.
Haiku hit a kernel panic on the first shutdown after the test. On a cold
restart of the same guest, the restored package matched again. A read-only
BFS check after remount examined 244,866 nodes and reported zero missing
allocations, zero double allocations and zero blocks that could be freed.

An orderly shutdown was attempted again after the connection was closed.
Haiku again entered the kernel debugger in its networking stack. The stopped
guest was terminated from the hypervisor; the offline qcow2 image check found
no structural errors. That image check is not a BFS scan: the last verified
BFS result above is from the cold restart **before the second panic**. The
shutdown fault remains unresolved; these results do not identify its cause.
