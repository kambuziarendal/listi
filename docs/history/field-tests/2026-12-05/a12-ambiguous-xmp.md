# Duplicate JPEGs with two candidate XMP sidecars — 2026-12-05

Installed Listi build `ea99b274c6e3d7c0`, on Haiku BFS. In Find duplicate files → Same contents (SHA-256), the Photo.jpg row reported “not verified: multiple same-stem XMP entries” when both Photo.xmp and Photo.XMP were present. Listi did not select either candidate. One candidate matched the partner image’s sidecar byte for byte and appeared in a separate duplicate-file group; that did not turn the ambiguous image row into a match.

In the control pair, each image had one sidecar and Listi correctly reported matching bytes. Independent readback confirmed all nine entries were unchanged. This tests the observed filename and byte comparison, not semantic XML equivalence or parity with another file manager.
