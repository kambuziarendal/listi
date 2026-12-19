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
