# Partial-copy review: distinguishing filenames

Linux host comparison against c334fa61, private patch SHA-256 cd85cb5599c8282da2ddf9967f618e368e68b2386e2910182981feef5435ed42. Six distinct on-disk names produced three distinct labels before the patch and six afterward. In particular, a newline no longer collides with a question mark or looks like a literal backslash followed by n. File contents stayed unchanged.

The harness exercised display expressions from the review dialog and receipt, not the native Haiku dialog or an actual resumed copy. This checks display only, not the preceding free-space estimate or general Unicode disambiguation.
