# XLSX cell excerpts in Inspector — 2026-12-05

In installed Haiku test build `07e6ccd69ffe4688`, selecting a workbook showed sheets in stored order and cells with their addresses and saved values. Empty cells and rows did not shift A1, C1 or B3. Inspector text matched an independent reading of both workbooks, including after switching back to the first.

Typing did not change the excerpt. A malformed workbook cleared the previous text; selecting a DOCX afterwards still showed its three paragraphs. All four files and their BFS attributes were unchanged. This verifies read-only excerpts, not Excel layout or formula recalculation.
