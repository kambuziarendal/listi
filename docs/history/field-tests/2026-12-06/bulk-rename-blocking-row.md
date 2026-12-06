# Bulk rename: identify the blocking row

Linux host check of Listi c334fa61 with private patch SHA-256 0ccc9410222c3240c0ca3acd1b83ef32854b933a31807c9df5a4f2962a09d3fb. With A→B, B→C, C→taken and D→free, the existing file named taken blocked the first three rows both before and after the change. Previously A and B reported only an unspecified blocked entry; the patched preview check identified rows 2 and 3 respectively. D stayed clear and no file was renamed. The Haiku dialog and Apply were not exercised.
