# Portable Shelf after a project folder move — 2026-12-05

Installed Haiku build `635e260e2bb7ab1a` exported two same-named files as ordered relative references. After quitting Listi and moving the project on the same BFS volume, import restored Ridge/Note.txt then Coast/Note.txt at their new paths. Their inode numbers (3324952 and 8146766) matched the originals, not the decoys left at the old paths.

Replacing the second original at its new path caused the entire import to be rejected. Only the pre-existing sentinel remained on the Shelf; the collection file's SHA-256 was unchanged. This tests explicit import on one volume, not cross-volume migration or competitor parity.
