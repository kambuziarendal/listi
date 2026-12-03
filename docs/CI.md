# Qualification gates

The workflow is configured for pushes and pull requests to `haiku-native`. Check the [run history](https://github.com/kambuziarendal/listi/actions/workflows/qualification.yml) for the exact commit and job. A configured workflow is not proof of a successful run or an enforced branch rule. A local Haiku
audit does not prove that GitHub Actions, the extended driver or physical
hardware passed. Keep the outcome for each separate lane.

## Portable (Linux)

In a clean checkout with Git, Bash, Python 3, Make and a C++17 compiler with
ASan/UBSan and SQLite, libarchive and Expat development packages, run `bash ci/portable.sh BASE`, replacing BASE with the commit on
which the change is based. This checks changed-line whitespace, Python syntax,
the native test inventory, deliberate runner failures, the F12 history tests, the POSIX transfer
fault suite and seeded parser/digest tests. It also runs the offline Python
music tests. Install FFmpeg (with AAC, MP3, Vorbis and Opus encoders) and
Chromaprint's `fpcalc` to include the real encoded-file and fingerprint checks;
missing tools are reported as skips. On GitHub a PR tests the merge SHA
against its base SHA. Logs record the checkout SHA, not just a branch name.
The hosted workflow budgets up to 60 minutes for package installation and a
separate 15 minutes for the test step. A provisioning failure is not a test
pass; inspect `portable-provision.log` separately from `portable.log`.
For changed C++ lines also see the [contributing guide](../CONTRIBUTING.md).

The gate-contract check runs the actual native runner with a tiny substitute
build tree on Linux. It asserts that a positive control exits zero, a compiler
error, failed assertion and missing case all exit nonzero, and none of the
three negative runs prints a final pass. This is a runner check, not a Haiku
application build. New top-level C++ tests must be in the native suite or
explicitly classified as special/optional.

## Native (Haiku x86_64 in a disposable overlay)

Use a clean checkout, Python 3, QEMU, OpenSSH, zstd, e2fsprogs and dosfstools on a disposable Linux host.
Never use an unreviewed checkout on a persistent workstation or runner: the
orchestration scripts themselves run on the host. The public CI workflow uses
GitHub-hosted throwaway runners only, never a persistent self-hosted runner,
never pull_request_target. No deployment rights, write tokens, secrets,
agent forwarding, caches or reusable host credentials are needed.

Hosted CI needs no repository variables: it fetches the public x86_64 beta6
guest and its public guest-only SSH test identity from
[anyvm-org/haiku-builder v2.0.3](https://github.com/anyvm-org/haiku-builder/releases/tag/v2.0.3).
Both SHA-256 digests are pinned in `ci/fetch-public-fixtures.sh`. Never use
this identity for other guests or services. The first boot of the disposable
overlay has outbound NAT to install test dependencies; that script, like the
rest of the PR, is not trusted host code. After a clean poweroff the same
overlay boots with restricted networking for source export, build and tests.
The workflow uploads an early preflight log even if fixture validation fails.
Package versions resolved at provisioning time are recorded in the native audit.

To run this same lane locally in a clean checkout on a disposable Linux host:

```sh
fixture=$(mktemp -d)
bash ci/fetch-public-fixtures.sh "$fixture" &&
python3 tests/run-ephemeral-audit.py --base "$fixture/haiku.qcow2" \
  --key "$fixture/guest-identity" --output "$fixture/evidence" \
  --provision-public-fixture --qualify-package
```

Alternatively prepare a powered-off **test-only** standalone qcow2 image (no backing file)
with a fresh Haiku x86_64 installation, GUI app_server, OpenSSH, GCC, Python
3, Make, Haiku build tools, development headers and required optional codecs.
See [verification](VERIFICATION.md#native-regression-audit-and-smoke-test).
Enable SSH for account `user` with a dedicated key pair for this image only.
The base should not contain Listi, prior checkouts, personal credentials,
host mounts or user data. Verify locally before using it as a public fixture:

```sh
test -z "$(git status --porcelain)" && \
python3 tests/run-ephemeral-audit.py --base /path/to/haiku.qcow2 \
  --key /path/to/fixture-only-key --output /path/to/new-evidence --qualify-package
```

This exports committed source, compares the source-file SHA-256 manifest in
the guest, builds and runs the full native audit with its built-in self-test,
rejects explicit skipped cases, builds a new HPKG, installs it *in the overlay*,
compares both installed package and executable byte-for-byte with the build,
checks that Listi supports Folder without becoming its default handler, compares
the packaged release and safety documents, and reruns the installed self-test.
The installed multiwindow test covers startup and relaunch, a window's
`hey` selection, a grouped file Undo/Redo, detach and closing the last window.
The installed selection test reads all three shell recipes from the packaged
[scripting guide](SCRIPTING.md). It discovers one of two windows, navigates,
and passes three local paths as separate arguments to the real `ls`, including
a filename with a trailing newline.
Keep source.txt (host, QEMU, commit and source archive digest), source.sha256,
verify.log, audit.log, installed.log, installed-multiwindow.log, installed-selection.log, the tested HPKG
and result.txt. The wrapper requires one
completion per selected program, rejects failed/skipped receipts and checks the
built and installed self-test counts against the PASS lines (at least 58 each).
A missing, incomplete, failed, focused or preflight result is not an installed
package pass. Preserve the process exit status as well as those logs. A timed-out GitHub job is not green. For local automation wrap
the command in an appropriate process-group timeout (e.g. GNU timeout 150m).
Focused or preflight-only runs are not accepted for package qualification.
Package qualification generates a prelinked ext2 image without mounting it on the
host. The native runner mounts a fresh copy for each of `archive-copy-inputs`
and `file-operation-faults`, and for the shared-file Inspector document and editor
checks. A separate disposable FAT32 image is used by `fat-move-choice`. The
archive and file-operation logs must show that both archive aliases
were tested and that refusing Trash for two linked names preserved the third.
The test records whether the Tracker string actually exists on the three-link
inode, separately from checking its value on the normal Trash volume. An absent
attribute on ext2 does not prove that a present attribute was preserved there.

Qualification artifacts are retained for 14 days and are not published as releases. Power-loss and physical USB behavior are not tested here.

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
Recovery and filesystem fault injection cases are in the full native suite.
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
  that cancelling does not fall back to a password, but a timeout does.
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

The [repository ruleset](https://github.com/kambuziarendal/listi/rules/28035107) requires an up-to-date pull request and both GitHub Actions checks: **Portable** and **Haiku native**. [PR #14](https://github.com/kambuziarendal/listi/pull/14) is a completed example. If a check fails, inspect its log and keep the first failure when reporting a retry. A local run cannot substitute for a missing required check.
