# DOCX text excerpts in Inspector — 2026-12-05

Passed in an installed Haiku test build based on 4c0a029bcd343d2f with local changes. Selecting Alpha, Bravo, then Alpha again showed the matching document each time. Text split across formatting runs remained one sentence. Typing did not edit the excerpt. Selecting an invalid DOCX cleared the previous text and showed an error. All three files were byte-identical after the test.

This was a read-only preview of main document text, not page layout or images. XLSX and PPTX were not tested. No release was made.
