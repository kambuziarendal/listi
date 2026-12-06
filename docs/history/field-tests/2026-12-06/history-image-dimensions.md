# Folder history: image dimensions in comparison headings

Linux host check against c334fa61, private patch SHA-256 fb7da8634edf342a8c43c0d22ea7c8bf7dbe943297d11067b8efc9f882e0513a. Previously neither heading showed dimensions. With Pillow-decoded fixtures and a bounds adapter, the compiled headings identified the saved PNG as 7 × 3 px and the current JPEG as 3 × 7 px. A 1 × 1 image retained its correct dimensions.

This tests the heading logic, not Haiku decoding, history storage or the installed comparison window.
