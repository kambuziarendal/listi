# Older files in the selected folder

Linux host check against c334fa61, patch 4872bfe285ce. In Properties → Calculate folder size → Show breakdown, the candidate lists immediate regular-file names with a modification time at least 365 days old. The recursive age total stayed at two unique old files before and after. The new list contained both names of one hard-linked file and excluded the nested file and the 364-day file. Names are for review, not a recommendation to delete. The GUI was inspected in source; no installed Haiku or release test.
