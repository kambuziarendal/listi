# Checksum verification after moving a directory

Linux host, c334fa61. SHA-256 and SFV both reported Match before and after moving the containing tree on one filesystem. With identical decoys at the old path and in the working directory, changing only the relocated file produced Changed; removing it produced Missing. Each verification used a fresh process. Cross-volume moves, concurrent relocation and the Haiku GUI were not tested.
