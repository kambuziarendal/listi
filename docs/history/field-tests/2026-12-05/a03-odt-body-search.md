# A03: Search in ODT body text — 2026-12-05

Installed build 03cd169f3f0018d4 missed a word split across a formatting span in a compressed ODT paragraph and returned a document containing it only in its title. With the same persistent raw-file index, build 5321ea43d4a7dd6b returned exactly morning.odt and the plain-text control memo.txt. Title-only, filename-only and neutral controls were absent. A fresh process repeated the result: five examined, none skipped, none reindexed. All five files remained unchanged.

This closes a body-text search gap for the tested ODT files. The candidate reads document text at query time; this is not evidence of an extracted-text index, other formats, or parity with a competing search engine.
