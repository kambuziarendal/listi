# Rechecking a multipart archive after selecting volume 2

On Linux, Listi c334fa61 initially verified both volumes. Replacing volume 1 with a different inode and content but identical size and mtime, or removing it, made verification identify set.7z.001 as changed or missing. Adding an unrelated file did not invalidate the set. Volume 2 was unchanged.

Evidence: blend-arkivdel-utskifting-6294/host.log (three before/after cases). No patch, extraction, Haiku GUI test or release.
