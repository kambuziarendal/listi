# Importing a path list from the file context menu

Baseline c334fa61 offered path-list import in the Listi menu only. Private patch 0562da4ffd75 adds both existing commands to the context menu for a single eligible local file and retains the existing base-folder chooser.

On Linux, a recording menu stub exposed LF and NUL commands for one eligible file, not for multiple selections. Separate filesystem tests passed for literal filenames, missing entries, truncated NUL input and replacement of the selected list. These checks did not exercise a native popup or the chooser. On Haiku, verify relative paths with a different base folder and rejection of a selection changed while the menu is open. Not installed or released.
