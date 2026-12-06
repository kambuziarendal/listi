# Descriptor-neutral journal trial and byte offsets

Installed Haiku, private 60ee9159: at the 32-descriptor limit the competing duplicate and stage open succeeded (30 occupied before opening). The original, empty stage and readable Writing record survived without publication. Haiku rejected the write-only mapping; closing the last writer reduced allocation from 132 to 8 sectors at unchanged logical size. No end-to-end gain established.

Linux host, c334fa61 plus patch 9044d204: the first differing offsets 0, 26 and 4095 also appeared as 0x0, 0x1A and 0xFFF. Identical files still reported no difference. GUI and external editor not tested.
