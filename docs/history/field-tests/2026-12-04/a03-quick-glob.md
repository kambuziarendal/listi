# Optional glob in the local folder filter

Candidate: 6c40c937ac31c4142032382ae8a5a5c2a16db0c4; baseline: 9129621. Both revisions ran the local panel model on Linux with Haiku headers and a host Unicode bridge.

With Glob off, both treated `*.txt` literally. With Glob on, the candidate showed notes.txt and literal*.txt, but not NOTES.TXT or notes.txt.bak. The parent row stayed visible. Hidden selections did not return after clearing the filter, and the Unicode question-mark fixture passed.

This was a model test, not an installed Haiku test. Checkbox interaction, rendering and saved-state serialization were not exercised on Haiku.
