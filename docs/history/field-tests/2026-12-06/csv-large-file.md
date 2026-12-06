# CSV export: logical size above 4 GiB

At c334fa61b0646d9e, the Linux host adapter passed stat-derived panel entries to FreezeFileList. An independent CSV parser verified names, paths, row order and types. The sparse image exported as 4294967297 bytes, the empty file as 0 and the directory with a blank size. Component coverage only; no GUI or release claim.
