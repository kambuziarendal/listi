# Find two names last recorded in the same directory

Linux host check against c334fa61 (private patch SHA-256 prefix 4bfa2c374abb). The original substring query returned five matches before and after the change. An exact A + B query returned only AB/A: a B recorded in another directory did not qualify. B + C, A + C, catalog-root and invalid-name cases also passed on replay.

These are last-known paths from one saved catalog, not confirmation that either file still exists. The test exercised the lookup methods, not the Haiku build, GUI or disconnected-volume status. Nothing was released.
