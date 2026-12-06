# Verify a SHA-256 manifest saved with a UTF-8 BOM
Linux host only, base c334fa61, private patch SHA-256 86603791ab422c0b66840f37fd6e42f3e88d34973cc18103c46cb6c4f9e7055d. A leading BOM previously rejected a valid first record or header. Both now matched; wrong hashes still failed and an interior BOM remained invalid. No installed GUI qualification.
