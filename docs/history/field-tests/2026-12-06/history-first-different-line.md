# Folder history: first differing line

Compare with current previously displayed two texts without locating their difference. On Linux, the patched view logic identified line 3 in the UTF-8 fixture despite mixed line endings. When only line endings differed, it reported equal displayed text, not byte-identical files. Images and unavailable text produced no text verdict.

Base: c334fa61. Private patch SHA-256: 8136537e48b607ae3ff503ef35381bde37df17494d05f5ae9218c37c0b8cd6c8. The host test used a minimal view adapter; actual history-store reads, the installed Haiku window and public releases were not tested.
