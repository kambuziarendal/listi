# Set up a GitHub App for Listi

This source tree has no registered Listi client ID.
The owner must create a **GitHub App** under the owner’s **Settings >
Developer settings > GitHub Apps > New GitHub App**. Give it a Listi name
and its real homepage. Enable **Device Flow**, disable unneeded webhooks,
grant repository **Contents: Read-only** and required **Metadata: Read-only**
only, and leave account/organization permissions unset. Choose the intended
installation audience. Install the app in the account or organization
holding the private repository, choosing **Only select repositories**.
Provide the app’s **Client ID** (not its numeric App ID, client secret or
private key) to Listi users. Paste the ID in the sign-in window or set the
public `LISTI_GITHUB_CLIENT_ID` environment variable before launching Listi.
No client secret, private key, broad OAuth `repo` scope, or token in a
command line is needed.

[Sign in to browse a private repository](../user/guide/servers-and-github.md#optional-access-to-private-github-repositories).
