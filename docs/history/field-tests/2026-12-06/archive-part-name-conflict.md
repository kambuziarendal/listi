# Duplicate archive parts: identify both files

Linux host, Listi c334fa61, private patch SHA-256 32d359902a40b0814248e235137846bae2d4257495f44d8c04dc8c78f48d7a1a. During volume discovery, the original error reported only a duplicate number. The patched version named both box.7z.001 and BOX.7z.0001. It also identified both conflicting RAR filenames and escaped embedded newlines on one line. Unique parts 1 and 2 were still found before and after. Empty files exercised discovery, not extraction or the Haiku UI.
