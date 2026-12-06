# Journal page boundaries and split-set collisions

Haiku, 9aec647c: 849 of 4,071 ordinary journal updates crossed a 4 KiB boundary in each of three 1,024-file runs. Matching each crossing by phase, segment and write length gave cumulative write/sync/close differences of +0.031, +0.087 and −0.028 seconds. No consistent penalty; do not pad records. This is not an end-to-end copy benchmark. Barriers unchanged.

Linux host, c334fa61: splitting a second source to the same parts directory failed with File exists. All three original parts and the manifest retained their hashes. With a fresh directory for the second source, both sets reassembled byte-for-byte. Not installed GUI or release qualification.
