# Regex length errors distinguish bytes from characters

Linux host, private patch 32e8827c against c334fa61 (0.38.2-1). The shared pattern validator still accepted and matched 64 copies of ø (128 UTF-8 bytes). Previously both oversized inputs reported only the limit. With the patch, 65 copies of ø reported 130 bytes and 129 ASCII characters reported 129 bytes, each against the 128-byte maximum. A malformed short pattern still returned a syntax error. Validator only; no GUI, Haiku or release test.
