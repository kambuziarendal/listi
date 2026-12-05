# Duplicate JPEGs with one missing XMP sidecar — 2026-12-05

Installed Listi ea99b274c6e3d7c0 passed without a product change. In View → Find duplicate files → Same contents (SHA-256), two byte-identical JPEG pairs exercised both report positions: A/Photo.jpg and D/Frame.jpg showed “XMP sidecar: none found”; their partners showed B/Photo.XmP and C/Frame.xmp respectively. Neither pair claimed matching XMP bytes. Photo-extra.xmp was not associated with Photo.jpg.

Independent decoding and XML readback confirmed the fixtures. All seven files retained their paths, bytes and identities. This checks a single unambiguous sidecar in the same folder, not general file-family equivalence or safe deletion.
