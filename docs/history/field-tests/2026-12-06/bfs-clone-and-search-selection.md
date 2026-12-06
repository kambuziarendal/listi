# BFS publication design and search selection — 2026-12-06

Copy reference 1064ba44, product base c334fa61: a source review at Haiku 874f0cea found no BFS operation to clone a complete staging file into an exclusively created destination. The file map describes blocks; it does not transfer ownership. Sharing their addresses would make cleanup unsafe. No new candidate or timing. In the earlier 1,024-file profile the byte/hash loop accounted for 0.377 s of 12.739 s in publication; destination close alone took 4.741 s.

Separately, a Linux list adapter on c334fa61 lost selection when switching between flat and grouped name-search results. With private patch 2cabcdc0, /B/same stayed selected in both directions despite /A/same; an initially empty selection stayed empty. Haiku-header syntax passed. Native GUI scrolling and activation were not tested.
