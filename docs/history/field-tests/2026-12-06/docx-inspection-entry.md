# DOCX comparison from Inspect first text difference

Private patch 59b1f17e162f (SHA-256), against c334fa61b0646d9e. A Linux harness exercised the selected-pair inspection routine: seven DOCX pairs produced the expected extracted-line differences, matches, truncation or extraction error. Equal excerpts do not establish identical documents. Byte inspection, stale revision and cancellation checks passed.

No native build, menu interaction, folder-route qualification or public release was tested.
