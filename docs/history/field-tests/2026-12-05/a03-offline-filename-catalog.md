# Offline filename search after relaunch — 2026-12-05

Installed Haiku build `2f79130161009393` passed. Unlike the preceding ODT content-index test, this check used a saved catalog of filenames. After cataloging three files, quitting normally and moving the source folder, a fresh Listi process found both matching names at their distinct last-known paths. The results were marked offline and offered no open action. A same-name file in the active folder was excluded; an unmatched query returned no rows.

All four files and the saved catalog remained unchanged. This covers one manually cataloged local folder, not physical volume removal, reconnection, or parity with another file manager.
