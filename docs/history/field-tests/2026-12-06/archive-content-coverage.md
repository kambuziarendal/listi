# Checking a source folder against an archive

Linux host, base c334fa61 plus the two-root patch and archive-coverage patch a3bf6787111c. Different names with identical bytes matched. A same-name XMP with different bytes and a unique source file were reported missing. When an archive file or subtree could not be read, both negative results became unknown; the verified match survived. An unreadable source file alone yielded one match, one missing and one unknown.

The scan checked ordinary files by SHA-256 without following links. This is not an atomic snapshot or proof of an independent backup. Volume classification was stubbed; native Haiku UI and I/O cancellation remain untested.
