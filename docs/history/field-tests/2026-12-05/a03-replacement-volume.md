# Offline catalog: replacement volume at the same path

Installed Haiku build `6ed6c91b6f22c6dd`, 2026-12-05. The earlier reconnect test covered the return of the original source. Here, a separately formatted BFS image took its place with the same label, mount path and three matching relative filenames.

Listi still showed the original three saved paths as offline. Refresh rejected the replacement and left the catalog SHA-256 unchanged. After the original volume returned, Refresh picked up a rename and a deletion. A fresh process showed exactly the two surviving matches, excluding both the replacement-only file and a similarly named control file.

Passed without a product change. This covers clean remounts of independently registered file-backed volumes, not cloned images, physical USB or abrupt removal.
