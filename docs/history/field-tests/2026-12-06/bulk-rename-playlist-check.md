# Bulk rename: checking a copied M3U8 before Apply

Linux host probe against c334fa61, private patch 51dd0da3349f. The original dialog had no playlist check. Given eight playlist lines and three proposed renames, the patched comparison reported lines 2–4, including both sides of an a/b name swap. A subpath, another root and a URL did not match by basename. Nothing was rewritten.

This checks literal names in a playlist from the same folder, not file identity or all possible references. Haiku build, clipboard and pending GUI edits remain untested.
