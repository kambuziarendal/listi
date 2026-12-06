# Archive creation history: destination display — 2026-12-06

On Linux, a newline in an archive destination added a fifth line to the four-line history summary. With the private patch, the newline was displayed as a literal escape and the summary retained four lines. A filename containing a literal backslash followed by n remained distinguishable. The occupied-target status was byte-identical.

Tested ArchiveCreationHistory::Summary directly on Listi 0.38.2-1, base c334fa61b0646d9e, patch SHA-256 7538bde626e5b5e32ce36754409e7e042e339a62ed3699f408d977da7ed4f6de. No archive job, persistence or Haiku UI test.
