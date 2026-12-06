# Empty subfolders in Properties

On c334fa61, a private patch lets Properties list immediate subfolders observed empty during a completed folder-size scan. Zero logical bytes alone do not establish emptiness.

In a Linux probe all six directories measured zero bytes. Only the empty directory qualified; directories containing a hidden file, hard link, subdirectory, dangling symlink or FIFO did not. An injected scan error excluded the otherwise empty directory.

Patch SHA-256: 653feadf9fe91a69e864f5cd4b08226f8d2772fc0b483ccfd4820e6e9a8a0c49. The Haiku build, button and rescan flow remain untested.
