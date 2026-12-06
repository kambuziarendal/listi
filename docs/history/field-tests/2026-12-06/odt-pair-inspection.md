# ODT pair inspection — 2026-12-06

On Linux, InspectSelectedPair previously rejected an ODT pair as non-UTF-8. With private patch b62c702918c4 applied after DOCX patch 59b1f17e162f on c334fa61, it identified the first differing extracted line (line 2) with context from both sides. Equal body text did not imply equal bytes. Matching truncated prefixes were inconclusive. Checks included malformed and empty input, stale selection, cancellation and seven DOCX regression pairs. Haiku build and GUI interaction remain untested.
