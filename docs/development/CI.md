# Qualification gates

The workflow runs on pushes and pull requests to `haiku-native` and can also be dispatched manually. Both jobs are restricted to public repositories. Check the [run history](https://github.com/kambuziarendal/listi/actions/workflows/qualification.yml) for the exact commit and job. A configured workflow is not proof of a successful run or an enforced branch rule. A local Haiku
audit does not prove that GitHub Actions, the extended driver or physical
hardware passed. [PR #32 checks](https://github.com/kambuziarendal/listi/pull/32/checks) concern the integration of the test branch. They are not the checks of the [downloadable 6466 HPKG](https://github.com/kambuziarendal/listi/blob/8cbea7cb2c19f9f15843f5cbe3782f3eb0183bb0/testing/evidence/0.38.2-6466.md): that VM ran the focused folder-comparison regression and installed self-test, not all 158 required native programs.

## Portable (Linux)

In a clean checkout with Git, Bash, Python 3, Make and a C++17 compiler with
ASan/UBSan and SQLite, libarchive and Expat development packages, run `bash ci/portable.sh BASE`, replacing BASE with the commit on
which the change is based. This checks documentation links and versions, changed-line whitespace, Python syntax,
the native test inventory, deliberate runner failures, the F12 history tests, the POSIX transfer
fault suite and seeded parser/digest tests. It also runs the Python tests under `tests/`, including documentation, feature claims, document excerpts and offline music tests. Install FFmpeg (with AAC, MP3, Vorbis and Opus encoders) and
Chromaprint's `fpcalc` to include the real encoded-file and fingerprint checks;
missing tools are reported as skips. On GitHub a PR tests the merge SHA
against its base SHA. Logs record the checkout SHA, not just a branch name.
The hosted workflow budgets up to 60 minutes for package installation and a
separate 15 minutes for the test step. A provisioning failure is not a test
pass; inspect `portable-provision.log` separately from `portable.log`.
For changed C++ lines also see the [contributing guide](../../CONTRIBUTING.md).

The gate-contract check runs the actual native runner with a tiny substitute
build tree on Linux. It asserts that a positive control exits zero, a compiler
error, failed assertion and missing case all exit nonzero, and none of the
three negative runs prints a final pass. This is a runner check, not a Haiku
application build. New top-level C++ tests must be in the native suite or
explicitly classified as special/optional.

## Native (Haiku x86_64 in a disposable overlay)

The hosted job uses a disposable Haiku guest on a GitHub-hosted runner. For required tools, fixture validation, exact local reproduction, pass criteria and artifacts, see [Run the installed package gate](TESTING.md#run-the-installed-package-gate). A successful source-only run does not qualify the installed HPKG.

## Extended (explicitly configured disposable environment only)

Prepare a test-only image additionally containing a writable, disposable BFS
volume mounted at /ListiTest (at most 128 MiB, distinct from /tmp, e.g. a
small second partition of the overlay-backed guest disk). Include the private
test CA's **public certificate** in the trust store actually used by Haiku
curl; no TLS bypass. Use a test server certificate for IP SAN 127.0.0.1 signed
by that CA. Store the server cert and key on the isolated host as ftps.pem and
ftps.key in an owner-only fixture directory. Do not use a real CA or a real
service key. The production trust stores are not accessed or modified.

Use a fresh Linux runner or isolated network namespace with dedicated free
loopback ports 1445, 2121, 2143, 2222, 23990, 31000 to 31019 and 31300 to
31309. Install the Python fixture dependencies in a test virtual environment
(impacket 0.13.1, paramiko 5.1.0, pyftpdlib 2.2.0 and pyOpenSSL 26.4.0).
Allow SSH remote TCP forwarding *in the disposable guest only*. From that
Python environment:

```sh
python3 tests/run-ephemeral-audit.py --base /path/to/test-image.qcow2 \
  --key /path/to/fixture-only-key --extended-fixture /path/to/test-tls-directory \
  --output /path/to/new-extended-evidence
```

This requests the same full source and installed-package audit, runs the
staging-budget and cross-volume tests, builds the interruption client from
the same objects, generates synthetic archive fixtures and runs the installed
virtual test with SMB, FTP, SFTP and certificate-verified FTPS over loopback.
It then requires 22 real-protocol cases with server-side checks: nine interruption/control
cases each for SMB and SFTP, plus four FTP cases covering refusal at free and occupied names,
interrupted downloads and cancellation. The FTP fixture checks that no mutation command was sent. FTPS is covered by the installed virtual test.
Use `python3 tests/run-network-interruptions.py --list` for the current case names. The [historical 27-case matrix](../history/reliability-hardening.md) tested different FTP behavior; its count is not a target for this runner. Recovery and filesystem fault injection cases are in the full native suite.
Data files, shares, configured keys and raw images are not Actions artifacts.
Use a dedicated host; the legacy fixture has fixed ports. The extended lane
is **not** a required hosted check and its absence does not qualify it.

## Focused FTP/SFTP metadata regression

Start `python3 tests/network-metadata-fixture.py /path/to/new-fixture-directory`
on the host with pyftpdlib and Paramiko installed. From a disposable Haiku guest,
use SSH reverse TCP forwards to host loopback on ports 2127, 2227 and 31270.
Copy the generated fixture `known_hosts` into the guest, then run:

```sh
make
LISTI_METADATA_KNOWN_HOSTS=/path/to/fixture-known-hosts \
  python3 tests/run-native-audit.py network-metadata
```

Restart the fixture with a fresh directory for each test run: the FTP transfer
test changes one fixture file while sending it. This optional case checks
ordinary FTP transfers, conflicting FTP listing types (including directory markers in either order), and SFTP file STAT, not a transactional snapshot
guarantee or a full protocol qualification.

For focused SFTP checks, use the same fixture with these environment variables:

- `LISTI_SFTP_CONFLICT_ONLY=1` checks that a download does not replace an occupied local filename.
- `LISTI_SFTP_COMPARE_SIZE=8` or `64` compares a local tree to SFTP by SHA-256.
  Count `SFTP-CONNECT` lines on the fixture server during each separate run.
- `LISTI_SFTP_AUTH_CASE=port-pins` also needs `LISTI_METADATA_WRONG_HOSTS`
  pointing at the fixture’s `wrong_known_hosts`.
- `LISTI_SFTP_AUTH_CASE=agent` needs a disposable SSH agent with the fixture's
  client key loaded. It checks cancellation followed by a successful transfer.
- `LISTI_SFTP_AUTH_CASE=agent-password` uses a silent fixture agent. It checks
  that canceling does not fall back to a password, but a timeout does.
- `LISTI_SFTP_TRANSFER_ONLY=1` includes the sparse-directory comparison. Start
  a fresh fixture to trigger the change in an already-hashed file.

## Enabling public CI without paid services

The workflow uses standard GitHub-hosted runners on public repositories. On a
fork, enable Actions and keep workflow token permissions read-only. The jobs
are disabled in private repositories; a skipped job does not qualify a build.
Use the pinned public test image or supply **all four** repository variables:
`LISTI_CI_IMAGE_URL`, `LISTI_CI_IMAGE_SHA256`, `LISTI_CI_IDENTITY_URL` and
`LISTI_CI_IDENTITY_SHA256`. Overrides must be public, disposable test fixtures.
Partial overrides and checksum mismatches fail the native job.

### Enforced on haiku-native

Use the [repository ruleset](https://github.com/kambuziarendal/listi/rules/28035107) to check current enforcement. As checked on December 7, 2026, `haiku-native` requires an up-to-date pull request and both checks, **Portable** and **Haiku native**, from GitHub Actions (app ID 15368). No approving review is required, and administrators have no bypass. [PR #14](https://github.com/kambuziarendal/listi/pull/14) is a historical example. If a check fails, inspect its log and keep the first failure when reporting a retry. A local run cannot substitute for a missing required check.
