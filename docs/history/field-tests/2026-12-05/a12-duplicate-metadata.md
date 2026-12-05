# Duplicate review: BFS attributes (2026-12-05)

Installed Listi 79394afc16779bbf identified two SHA-256 duplicate pairs but did not distinguish their BFS attributes. With the same four files, installed candidate 09d4f8e8581d3892 flagged META:keyw as differing in value for one pair and reported matching attributes for the control pair. The report named the attribute without displaying its values. Size-only scans did not claim content or attribute equality.

Independent before/after reads matched for all four files, including their attributes. This tests read-only review, not removal or parity with Directory Opus. No product release.
