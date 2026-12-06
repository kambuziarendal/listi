# Duplicate report display boundary

Linux formatter test against c334fa61, private patch 14d0be03. With groups of 2,000 and 3 paths the patched report omits the empty second heading and reports 2,000 of 2,003 paths. With 1,999 and 4 it retains the partially visible group. Exactly 2,000 paths and a small complete report remain untruncated. No scan or Haiku UI tested.
