# Paste paths as a panel

Linux host comparison against c334fa61, private patch f790eef6d772. For the same relative path containing a space and no final newline, the existing LF list-file importer reported zero hits and a missing terminator. The clipboard-text parser resolved one hit to the original file without creating a list file. The existing file parser retained its terminator requirement.

Host checks covered LF/CRLF, literal path names, identity, missing entries, embedded NUL rejection, limits and cancellation. This tests the parser, not a Haiku build, live clipboard, menu click or navigation. No public release was tested.
