# Remembering a custom sort column on Haiku — 2026-12-05

In installed Listi, candidate `1482e5c0e0ea5de6` reverted to name order after a normal quit even when the folder view was remembered.

With candidate `40781c79b4afffa1`, a fresh Listi process reopened the test folder sorted by its BFS string attribute, QA:Priority, descending: Zulu, Pine, Able. No second sort click was needed. A control folder retained ascending size order (9, 20, 31 bytes). All six files and their attribute values were unchanged.

This verifies one custom primary sort key in Details view, not a complete folder layout or parity with Directory Opus or Dolphin.
