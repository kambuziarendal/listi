# Duplicate images with XMP sidecars — 2026-12-05

In installed Haiku Listi, View → Find duplicate files → Same contents (SHA-256) found two byte-identical JPEG pairs. Build d56a72ed16faaf67 reported image attributes but no sidecar status. Build ea99b274c6e3d7c0 distinguished the red pair’s differing XMP bytes (Amber vs Green) from the blue pair’s matching XMP bytes, despite equal sidecar size and modification time. The third duplicate group was the matching XMP pair, not another image pair.

An independent decoder and XML reader confirmed the fixtures. All nine files remained unchanged. Four native suites and 62 self-checks passed. This tests associated XMP bytes, not XML equivalence, whole-family interchangeability or safe deletion. No competitor comparison was performed.
