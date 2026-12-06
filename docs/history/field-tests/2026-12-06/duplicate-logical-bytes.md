# Duplicate review: count files, not hard-link names

Linux host, base c334fa61b0646d9e, patch SHA-256 177483256512edbc394db75a28ea8894c73c24ce721c383284932b5340efe128. The compiled report previously showed three paths of 11 bytes each. With two names for one inode and a separate identical file, it now reports two distinct files and 11 logical bytes beyond one copy. Hard links alone and empty copies contributed zero. Name/size mode did not report duplicate bytes.

The harness checked file identities and SHA-256 on a real filesystem and supplied the groups directly. This tests report formatting and accounting, not the Haiku scanner or installed GUI. Logical bytes are not an estimate of recoverable disk space.
