# Refresh with an active filename filter

Installed Listi 0.38.2-1 (18caf18164e7), Haiku on BFS: passed. In a three-file directory, an external process replaced match-old.txt with match-new.txt. After Listi > Refresh, the active literal filter remained match-. The selected paths were exactly match-new.txt and match-stays.txt, matching an independent directory listing. The unmodified control.txt remained on disk and outside the selection.

Unlike the earlier static-directory check, this exercises a changed result set with an unchanged count. Automatic refresh timing was not measured.
