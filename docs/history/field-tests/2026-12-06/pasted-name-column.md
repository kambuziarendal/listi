# Pasting a column of names into a bulk rename preview — 2026-12-06

Host-only C++17 test (BLEND-NAVNEKOLONNE-6210). Each pasted line maps to the full source path captured for the corresponding selected row. Reordering the selection changes the mapping; identical basenames in different directories do not collide.

The assertions passed with warnings treated as errors. They cover LF and CRLF, an optional final line ending, and rejection of empty names, path input and row-count mismatches without partial overrides. Cycles and duplicate destinations pass parsing: the rename preview must still check whether the operation can proceed.

No files were renamed. The helper was not integrated or tested in the Haiku GUI. Integration must retain the original selection order, reject stale selections and respect music-template mode, which takes precedence over name overrides.
