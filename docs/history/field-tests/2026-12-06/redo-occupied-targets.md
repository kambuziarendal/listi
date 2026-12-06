# Redo bulk rename: occupied targets

Haiku GUI, candidate ec507eefa229bcdf. After renaming two files and undoing the operation, an independent writer occupied north.txt. Redo correctly identified zulu.txt as the source and north.txt as the blocked destination. With both destinations occupied, the receipt listed each collision on its own row without blaming one source in the heading.

Both refusals completed zero operations. Reopening the directory confirmed identical names, bytes, inodes, ownership, modes, captured timestamps and attributes. Redo remained available. Native bulk rename tests and the self-test passed.
