# Servers and GitHub

[Workflow guide](index.md)

## Browse a public GitHub repository

Enter the repository URL, for example `https://github.com/github/gitignore`,
in a panel’s path field and press Enter. Open folders as usual; Listi reads
the default branch through GitHub’s public API. No clone, token or sign-in is
needed. To download a file, open its local destination folder in the other
panel, select one ordinary file in the GitHub panel, and choose **Files > Transfer and clipboard >
Copy to other panel**. An occupied destination name is not replaced.

This is a read-only view of the Git tree, not a checkout. It does not follow
symlinks or submodules, switch branches, or download entire folders. A Git LFS
pointer is a repository file, not the large object it refers to. Failed or
incomplete listings are reported as errors. If GitHub limits anonymous
requests, wait before reloading the folder.

## Optional access to private GitHub repositories

Public browsing does not need an account. For a private repository, open
**Listi > Connections > Sign in to GitHub…**. Choose one of these read-only workflows:

- **GitHub App:** enter the public client ID for the Listi GitHub App (or
  use the ID prefilled from `LISTI_GITHUB_CLIENT_ID`) and click **Sign in
  with browser**. Listi opens **https://github.com/login/device** in your
  ordinary browser. Enter the short code displayed in Listi there, check the
  app name and approve. **Cancel sign-in** abandons a pending request. If a
  code expires or you deny access, start again to get a fresh code. This
  uses a GitHub App user token, not an installation token: only repositories
  available to both your account and the app installation are accessible.
- **Fine-grained personal access token:** on GitHub, go to **Settings >
  Developer settings > Personal access tokens > Fine-grained tokens**.
  Choose the appropriate resource owner, **Only select repositories**, an
  expiry, and **Contents: Read-only** with the required **Metadata:
  Read-only**. Leave other permissions ungranted. Enter the token only in
  Listi’s masked **Fine-grained read token** field and click **Use token**.
  This is a separate fallback: access is governed by that token and any
  organization approval, not by a Listi app installation. Listi issues
  read requests; it cannot reduce the privileges of a token issued elsewhere.

After Listi displays **Signed in as** and your account name, enter the
repository URL in the panel and use the same folder navigation and single-file
copy as above. Existing destination files are not overwritten. Listi keeps
the credential in RAM for this process; it does not save it in settings.
**Log out** clears local authorization, GitHub panel listings and GitHub
navigation history (including suspended tabs). It does not remove copies you
deliberately saved to disk, sign out your browser, or revoke a grant at
GitHub. Use GitHub’s settings if you want to revoke it there as well.

For administrators: [Set up a GitHub App for Listi](../../development/GITHUB-APP-SETUP.md).

## Network locations

SMB, SFTP, FTP and FTPS use the panel and job interface. Capabilities and recovery
behavior vary by protocol and server. Comparison or previews can cause network
reads, including downloading complete files. Keep credentials out of shared URLs,
screenshots and bug reports. A failed first login can be retried from **Connect**
without restarting. SMB needs the `samba4` package, which source builds after
the 6731 test package do not install automatically. After a successful directory listing, that server account
stays bound for the session so existing panels and queued jobs keep their account.
FTP browsing warns when entries have unknown types and omits them rather than
opening them as regular files.

A network copy transfers file contents, not Haiku BFS attributes. Downloads
apply available portable permissions and modification time. Uploads verify the
staged file contents before publication; an upload is not a promise to retain
source permissions, timestamps or other metadata on the server. Remote
progress can show the current file and bytes without a total. Job Details
distinguishes bytes acknowledged by the transport, verification of the staged
file, and publication under the final name. If publication is unknown, inspect
the final name and any reported recovery paths before retrying.

For a panel Copy, Rename, Move or Delete of a network entry, Listi rechecks the type and
the size, timestamp and provider identity that the selected row actually
supplied. With no stable server ID, a replacement with matching metadata
may be indistinguishable. This check does not lock out changes between the
last lookup and the server operation. Panel transfers retain the destination
identity from the displayed listing through queuing.

For SFTP and SMB folders, review the scrollable list before choosing **Delete
permanently**. Paths use URL spelling, and folders end in a slash. Listi
reads the selection before confirmation and compares it again when the job
starts. A failed or changed listing stops the job. Only confirmed paths are
submitted: files and links first, then folders deepest first. Each folder
must be empty. New names are never added to an existing job.

If deletion stops partway, earlier removals are not undone. Check Job Details
for acknowledged, unconfirmed and unprocessed entries. Refresh the server
listing and make a new selection before trying again. Do not assume an
unconfirmed request failed. A previous confirmation cannot be replayed.

Listi checks each name against its parent listing before removal, starting
at the SFTP server root or the SMB share. If a parent cannot be listed or
the spelling has changed, deletion stops. A link reported as such
is not traversed. A replaced parent or a link introduced after a check can
redirect a path. Avoid changing the tree during deletion. The server removes
by path, not by identity: a receipt confirms the request, not that a concurrent
replacement was impossible. If a folder in the chain lacks a stable server ID,
the affected removal receipt names such a folder. The selected folder's receipt
also flags this limitation, even when deletion stops partway.
FTP and implicit FTPS allow uploads of local regular
files to server-assigned names, not remote rename, replacement or deletion.

An SFTP transfer reuses its authenticated connection for the job, not the
metadata returned by earlier requests. It checks the named entry without
following its final symlink. It still enumerates a selected directory to
verify its contents; a special file outside that directory is not part of
the copy. Copy and Move reject a network destination inside any selected
source folder on the same server, before transferring the first entry.

When the SFTP server is on this computer, its folders may also be visible
in the local panel under different paths. Before copying in either direction,
Listi checks the whole selection for overlap. If it cannot distinguish the
destination from a selected source, it stops before asking about conflicts.
This can happen even with separate empty folders, or when updating a backup
that contains an unchanged subfolder alongside an edited file. Differences
outside that subfolder do not identify it. Listi limits how much data it
reads to distinguish folders: a difference outside the inspected bytes
may not be detected. If both folders are available locally, open both
in local panels and copy there instead. If a file changes during the
comparison, wait until the save finishes and retry.

Downloads cannot replace an existing local file. Uploads cannot replace an existing remote file:
none of the supported providers can atomically replace only the specific file
you selected. Upload under a different name instead.

For SFTP, open **Connect** and enter the address and username. Under **Advanced**,
**SSH private key** defaults to the first readable `id_ed25519`, `id_ecdsa` or
`id_rsa` in Haiku’s `~/config/settings/ssh/` directory, then `~/.ssh/`. For a custom login key, enter
its path (not its `.pub` file). For an encrypted key, Connect opens a masked passphrase prompt. You may also
fill **SSH key passphrase** under Advanced. Do not put it in **Password**. The passphrase is used locally to
unlock the key; it is not sent as the server password or saved to disk.
**SSH known hosts** identifies the server: keep the default if it already contains
a trusted key for the address you entered, or select a known_hosts file obtained
from the server administrator. An unknown or changed host key stops the connection
before your login key is checked. Verify the server fingerprint before trusting
a new key. For a nonstandard port the trusted entry must match that exact
`[host]:port` (a hashed entry also works). A key trusted for port 22 does not
authorize a different port. If Listi tries a local SSH agent, you can cancel
while it waits for the agent. If the agent times out after 20 seconds, Listi
can still try a password you supplied if the server accepts that method.
Choosing Cancel stops the attempt without trying the password.
