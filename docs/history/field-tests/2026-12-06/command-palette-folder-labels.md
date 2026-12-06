# Command palette: folder labels stay on one line

Linux host check against Listi 0.38.2-1 (c334fa61), private patch SHA-256 1c82d6782dc85378f12b08bb781b587bf252cf12969a0e8082a6c45875921838.

A newline in a folder name previously split its command label. With display escaping, the newline and a literal backslash followed by n produced distinct single-line labels; a tab in a saved-place label was escaped too. The production palette code returned two deduplicated choices before and after. Marker files read via the message paths confirmed both destinations; the panel selection was unchanged.

Haiku-header syntax check passed. The host used a message adapter: neither the Haiku window nor navigation message delivery was tested. No release change.
