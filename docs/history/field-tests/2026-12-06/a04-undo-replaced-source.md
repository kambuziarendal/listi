# Undo after a renamed file is replaced

On Haiku, private candidate 9b752f78bdc4c78a renamed two files successfully. A separate process then replaced north.txt with a different inode under the same name.

Undo refused the entire operation. Before-and-after disk reads matched for the replacement, the other renamed file and an unselected control, including identity, contents and attributes. Neither original name reappeared. Undo remained available and Redo stayed disabled.

The receipt correctly reported zero completions and one error, but did not identify north.txt as the changed entry. Its heading named south.txt, the unaffected file. Data protection passed; error attribution did not.
