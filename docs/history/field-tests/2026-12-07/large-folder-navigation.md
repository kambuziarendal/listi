# Open the correct note among 2,048 sibling folders

Installed Listi 28bca649905d1592 and Tracker both opened tray1731/Note.txt in StyledEdit via typed selection, despite a same-named decoy in the adjacent folder. Two runs each on the same Haiku VM, order Tracker/Listi/Listi/Tracker. Seconds from opening the parent to observed full list / verified target text:

- Tracker: 0.532 / 1.502; 0.581 / 1.734.
- Listi: 0.355 / 1.751; 0.353 / 1.748.

Earlier list completion did not yield earlier verified text. No cache reset; these observations do not establish general performance. All folder identities and both files' contents, inodes, modes and modification times survived. Suite exit 0. Navigation only, not a copy benchmark.
