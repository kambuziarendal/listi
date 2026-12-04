# Installed photo calendar: folder scope

Partial pass on Haiku, installed revision 18caf18. With one red PNG in the parent and two PNGs plus a text file in a child folder, Photo calendar showed one image from the parent instead of the three expected for recursive browsing. Opening the child directly showed both images and excluded the text file.

Screenshot pixel counts confirmed the red parent preview and green child preview (6,144 matching pixels each). Names, inodes, timestamps and hashes of all four source files remained unchanged. Recursive browsing did not pass; visual similarity and large-library performance were not tested.
