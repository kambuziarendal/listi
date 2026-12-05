# Offline filename catalog: reconnecting a BFS source — 2026-12-05

Installed build 2f79130161009393 still showed three saved paths as Offline after the same file-backed BFS volume returned. In 6ed6c91b6f22c6dd, a newly built catalog recognized the source after its mount ID changed. Refresh while disconnected left the saved catalog byte-identical.

After reconnection, manual refresh found the renamed file and the unchanged file, removed the old and deleted names, and excluded a same-name file in the active folder. Both paths persisted after Quit and relaunch. Older catalogs require a one-time rebuild for recognition. This checks filename snapshots after clean remount, not physical USB removal, content indexing, or competitor parity.
