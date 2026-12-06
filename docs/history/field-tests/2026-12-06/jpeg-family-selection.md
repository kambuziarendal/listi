# Select a DNG family from JPEG

On Linux, a panel adapter built from the selection methods at c334fa61 rejected a selected JPEG before private patch e22d58ea8af9 (SHA-256). Afterward, a unique visible DNG with the same case-sensitive stem selected the JPEG, DNG and matching XMP while preserving focus. Missing or ambiguous DNG matches left the selection unchanged. The original DNG entry passed both runs; links were excluded. This tests selection, not copying. Native Haiku build, filtering and GUI focus remain unverified.
