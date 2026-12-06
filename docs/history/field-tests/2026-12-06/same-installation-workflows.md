# Recent files, name search and linked panes on one installation

All three workflows passed in one running Haiku x86_64 process on private candidate ab778d0bfa51cfb5. Installed HPKG SHA-256: bce98cc635cac05e94fea1c2d1150fcc4c8908db82e5f5b8b9ce693f1541bb06. The public alpha with the same version number is a different package.

- Recently modified opened the newer of two identically named documents. Show Original selected the older document in its own directory.
- Name search narrowed from two matches to one and then none. Opening the single match displayed the expected document; an empty result did not open a stale match.
- Linked panes followed navigation in both directions. A missing counterpart left the other pane unchanged; returning and unlinking worked.

Fixture inventory remained unchanged. Suite exit: 0. This qualifies the three workflows together on this candidate, not a release or a performance measurement.
