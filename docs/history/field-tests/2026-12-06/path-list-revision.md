# Path list edited during import
Linux host, private patch ad715139 on c334fa61. A same-length edit between read blocks restored mtime but changed ctime. Both builds imported 4,097 rows including the edited last path. Only the patched build reported the list changed; both marked the unchanged control complete. This is a metadata signal, not a content hash. No GUI or BFS test.
