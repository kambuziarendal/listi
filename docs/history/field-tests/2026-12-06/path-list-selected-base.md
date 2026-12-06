# Selected base for path-list import

On Linux at c334fa61b0646d9e, ReadPathList resolved a relative entry to the correct path and inode in each of two selected directories. With an empty selected directory the entry remained unresolved, despite namesakes beside the list and in the working directory. An absolute entry retained its path and inode in all three runs. This tests the import function, not the graphical picker or installed Haiku build.

Raw host.log SHA-256: e830876a4627894a75bf9932c9d53a526839f8b7e3829e008d8cf15def4b8763.
