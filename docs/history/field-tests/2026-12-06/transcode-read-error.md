# Text conversion: source read failures

Linux host, Listi c334fa61, private patch SHA-256 7577b5679f3b1cab04c42044342ee5821152e320d09edd68b935f1418118ab8f. Injecting EIO inside UTF-8, inside a UTF-16 code unit and between surrogates previously reported malformed input. The patched converter reported a source read failure in all three cases. Ordinary EOF at the same positions retained the encoding errors; valid é still produced Windows-1252 byte E9. No Haiku UI or destination-file test.
