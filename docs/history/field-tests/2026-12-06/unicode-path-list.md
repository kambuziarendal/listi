# Canonically equivalent paths in a Linux path list

At c334fa61b0646d9e, importing two visually identical Café filenames (NFC and NFD) from an LF-delimited UTF-8 list preserved order and resolved distinct inodes 3309642 and 3309643. Removing the NFC file left exactly one unresolved entry; the NFD entry still resolved to 3309643. Linux import function only, not GUI or BFS.

Evidence: blend-stiliste-unicode-navnepar-6294/host.log, SHA-256 80fed8365f894dbd621a8752c39b889959c2c45bf1f3155e10597f31b2cd2814.
