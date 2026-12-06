# Keep individual names when loading a rename recipe

Linux host test against c334fa61, private patch SHA-256 741cc780d2f9851b01f8317b306c84cb75a19b1fa5e85a8fcd3f717c16094331. Previously, loading rules cleared a manual name. With the new option enabled, loading a different prefix preserved the override for /A/same without applying it to /B/same. Default loading still cleared overrides. Pending edits and conflicting music rules were rejected without changing state.

The test compiled RestoreRules with control adapters. Recipe storage, collision handling, actual files and the Haiku GUI were not exercised. No product release.
