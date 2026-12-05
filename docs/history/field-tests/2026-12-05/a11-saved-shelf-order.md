# 2026-12-05 — A11: saved Shelf order

Installed Listi 0.38.2-1 (build 821c62cbb4e03257) passed. Two Shelf collections referenced three different files named Note.txt. Moving Plain up, explicitly saving and replacing the test collection, quitting normally and loading it in a new process restored Coast, Plain, Ridge. The control still loaded as Coast, Ridge, Plain.

Independent collection-file inspection found only the intended position changes. Source contents, inodes and modification times were unchanged. Three native Shelf tests and 62 self-test checks passed. This tests manual save/load in the separate Shelf window, not automatic restoration, collection tabs or competitor parity.
