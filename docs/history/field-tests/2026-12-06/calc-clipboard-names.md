# Paste names from a spreadsheet column

Tested on Linux/X11 with LibreOffice Calc 25.2.3.2 and the private paste-names candidate based on c334fa61. Unlike the earlier parser-only check, the input was read from the X11 clipboard after copying a real cell selection.

Three populated cells produced the three expected names in order, preserving spaces, accented Latin characters and Japanese text. With three names expected, both a two-cell selection and a three-cell selection with a blank middle cell were rejected without returning a partial list.

This checks clipboard bytes and parsing, not Haiku preview, Apply, or on-disk renaming.
