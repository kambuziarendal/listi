# Editing a ZIP member on Haiku

Installed candidate `18caf18` opened a text member in StyledEdit. After editing, **Save archive as** created a sibling ZIP. An independent ZIP reader checked CRCs and confirmed the new text in the copy, unchanged bytes in the binary control member, and an unchanged SHA-256 for the original archive. The copy also contained explicit entries for the two existing directories.

Listi opened the edited copy: its path was ready and pointed inside the new ZIP. The driver's literal path comparison timed out on URL escaping. Closing the edit window separately was not verified; crash recovery was not tested.
