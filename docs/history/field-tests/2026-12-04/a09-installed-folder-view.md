# Folder sorting and column visibility in Details view

On Haiku, installed candidate 18caf18164e7db5f2f7523fa4b6f18b18547febc was tested with two BFS folders, each containing Alpha (30 bytes), Bravo (10) and Charlie (20). Sorting the first folder by size showed Bravo, Charlie, Alpha in both folders and on return. Sorting the second by name also changed the first: its previous size order was not restored. Saving the Appearance setting to hide Modified hid that column in both folders.

These results apply to navigation in one open panel. Persistence after restarting Listi, saved view modes and attribute columns were not tested.
