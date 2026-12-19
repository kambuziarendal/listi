# Private alpha build set

On a clean checkout, run the portable checks and export a new source file:

    python3 tests/test_candidate_set.py
    python3 packaging/candidate.py prepare INPUT.tar

Record the full revision and source SHA-256 separately. The tar is source only.
On a clean Haiku x86_64 builder with the native development dependencies,
verify the tar SHA-256 before using the script from that revision. Choose a
new absolute work path without spaces, outside any checkout:

    python3 packaging/candidate.py build INPUT.tar REVISION SOURCE_SHA256 NEW_WORK

Do not reuse a failed directory or complete it with files from another run.
Only accept the ZIP after VERIFIED and record its SHA-256 and manifest SHA-256
independently. The build inspects metadata, extracted payloads and a shared
per-run marker in all six packages. It does not install them or test launch.

On return, use the original source and independently recorded values:

    python3 packaging/candidate.py verify INPUT.tar REVISION SOURCE_SHA256 SET.zip ZIP_SHA256

Compare the printed manifest digest with the build record. This checks the
exact ZIP bytes, manifest, dependency declarations and all six package hashes.
It does not parse HPKG on the host and is not a signature. Native installation,
runtime tests and approval are separate gates.

## Binary identity and XML readers

The private builder generates build/ListiSet.h before compiling. Each of the
ten ELF images (including the Tracker add-on, command line tool, registration
helper and ListiHistory) embeds its role, package version and per-run ID.
The packager checks the x86_64 ELF tables and the stamp in a loadable segment,
records binary SHA-256 values outside the packages, and compares the extracted
bytes against that record. Keep the fresh work directory for review. This
detects accidental mixing; it does not authenticate an untrusted compiler.

HPKG requirements govern package resolution, not loose files. The first
image in the search path must itself export the correct role and build set
in addition to its API 1 entry point. An unidentified or mismatched copy
blocks that feature; check the reported path and install matching files.
Ordinary development builds use the development ID, not a candidate ID.
Restart Listi after changing an already loaded add-on.

Core EPUB identification and ODT body search, and the inspect add-on's
DOCX, PPTX and XLSX readers, open libexpat.so.1 or libexpat.so dynamically.
The native builder requires a successful XML parse with the same callbacks.
This tests the build environment only. On the target, check the installed
provider's package metadata and repeat the probe before qualification.
Do not derive an HPKG capability or minimum package version from a soname.

## Runtime requirements

The core and inspect packages both require `lib:libexpat`. Net requires
`lib:libsmbclient` for SMB and `lib:libcrypto` for subtitle integrity checks.
The core uses libcurl, libarchive, libssh2 and SQLite. Inspect uses libarchive
and calls `mutool` and `pdftoppm`. Let those providers resolve their own
dependencies, including GLib, Poppler, Cairo and libiconv. Do not copy
development packages or a builder's exact curl version into runtime metadata.

Python 3 is required to build and verify the set. After installation it is
needed for album lookups and music recognition, not for browsing or reading
local tags. Fingerprinting also needs Chromaprint's `fpcalc`. Check these
optional tools separately before testing those actions. ARJ compression,
LHA creation and Cabinet compression remain capability-gated.

Run `python3 tests/test_candidate_set.py` before exporting. Its independent
runtime list catches omissions that comparing a package to its own source
metadata cannot detect. Passing that check does not prove that a particular
Haiku repository can satisfy the requirements.
