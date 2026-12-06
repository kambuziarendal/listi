# Saving clipboard text when all suggested names are taken

Linux, Listi c334fa61, private patch 91cf97b5. With 1,000 text files occupying all default names, the original code suggested the occupied Clipboard 1000.txt. The patched code returned an empty name and prompted for another filename. Both versions suggested Clipboard.txt in an empty directory and Clipboard 17.txt when slot 17 was free.

The host adapter exercised the production naming loop. Both changed translation units passed syntax checks against Haiku headers. The installed dialog, clipboard, PNG path and actual save were not tested.
