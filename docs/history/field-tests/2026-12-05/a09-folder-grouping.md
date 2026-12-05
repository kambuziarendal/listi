# File-type grouping survives reopening one folder

On installed Haiku, Listi candidate `a124ffa5cb0a91fa` added a separate grouping choice absent from `d4bc597f57ba197c`. After a normal Quit and fresh direct opens, folder A showed three file-type groups, each sorted by ascending size. Folder B retained a flat list of 9, 17, 20, 31, 38 and 41 bytes.

Only A's grouping setting changed. Select All returned six file paths, not group headers. All twelve fixture files and their BFS attributes were unchanged. This tests one part of A09; Directory Opus and Dolphin were references, not measured competitors.
