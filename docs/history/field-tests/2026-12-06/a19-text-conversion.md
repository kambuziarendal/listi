# Text conversion from the file panel — 2026-12-06

Installed Haiku x86_64 Listi 0.38.2-1, source identity `8fdde15487683cfe`. Eight file-panel trials produced seven new files; each matched an independent Python codec reference byte for byte. Windows-1252/CRLF to UTF-8/LF included the last line beyond the preview. The reverse conversion preserved blank lines and the absence of a final newline. Explicit source selection produced the expected distinct outputs for ambiguous bytes.

Two-file selection converted both inputs. A mixed selection converted the representable file and rejected the other. Unrepresentable characters and occupied destinations produced visible errors without partial output. All eleven original files retained their contents, inode, mode, mtime, ctime and BFS attributes. This test did not cover UTF-16 or CSV/TSV.
