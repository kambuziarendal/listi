# Remembering visible columns independently of sort — 2026-12-05

In installed Listi at `40781c79b4afffa1`, a folder sorted by size lost its visible QA:Priority column after Quit and direct reopening. In candidate `d4bc597f57ba197c`, folder A reopened with that column visible and sizes in ascending order (9, 20, 31 bytes). Folder B reopened with the column hidden and names in descending order (Charlie, Bravo, Alfa), although all six files carried the attribute.

Only A’s saved column selection changed. Global defaults, B’s settings, file contents and attribute values were unchanged. This narrows the per-folder layout gap; neither competitor was tested, and this does not establish complete layout support.
