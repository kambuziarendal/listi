# Offline catalog refresh: which paths changed?

On Linux, the report function from the private patch against c334fa61 (SHA-256 prefix cb3e0d15bf52) compared two synthetic catalogs: one relative path was newly recorded and two were no longer recorded. Equal basenames in different directories stayed distinct. Reordering produced no changes; six additions yielded a total of six with five examples.

This compares names, not identity or contents. An absent path does not prove deletion. Source inspection placed the report after successful refresh and save; Haiku storage and GUI behavior were not tested.
