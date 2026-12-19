# Plugins

Listi loads optional features as Haiku add-ons. Each add-on has a separate build
target and HPKG. Installing the core does not install the add-ons.

## Contract and discovery

- The public ABI in `include/listi/PluginApi.h` is the single definition.
  The old core header only forwards to it. No C++ containers, objects or
  exceptions cross the ABI; callbacks are synchronous unless explicitly
  documented otherwise.
- Each exported table starts with magic, API version and add-on identity.
  The loader checks these before reading required callbacks. Existing archive
  and Office tables use the generic symbol; independent capability tables
  use their own symbols. For an incompatible change, use a new symbol or
  bump the API and the matching package requirement.
- Packages require both the shared API and the exact core build
  (`listi_build`). Qualify the core and its add-ons as one candidate.
- The loader looks in `add-ons/Listi/<name>`, first in user non-packaged,
  then user, system non-packaged and system package directories. The first
  copy found decides. `LISTI_PLUGIN_DIR` replaces this search for development
  and tests. An absent or rejected add-on must not activate its features.

A package suffix on a menu command explains a missing capability. Invoking
the command reports the loader failure or names the package to install.
The host checks again on invocation, including context menus and CLI restarts.
External Terminal does not require the tools add-on. Local media playback does
not require network providers. A loaded add-on stays in memory until exit;
restart Listi after replacing packages. Package versions are enforced by the
package manager. Independently, the loader requires the data symbol
`listi_plugin_build_v1` from the selected image. It must match the add-on name,
package version and build set of this core. A loose API 1 copy with an unknown
or different build blocks the feature rather than falling through silently.
Check the first path in the loader diagnostic. Development builds share the
development ID; each private candidate has a distinct ID.

## Package scope

| Package | Work owned by the add-on | Work retained by the host |
|---|---|---|
| `listi_archive_extra` | AR, ARJ, CAB, RAR Store and conditional LHA writers | Staging, publication and source verification |
| `listi_inspect` | DOCX/XLSX/PPTX excerpts, EPUB/PDF renderer arguments and photo calendar traversal and date grouping policy | Preview UI, renderer process control, image decoding and ordered calendar storage |
| `listi_media` | Playlist bytes, artwork priority, edition matching, recognition request encoding, organizer video naming, audiobook disc grouping, audiobook/podcast ordering player queue navigation and folder-player tick decisions | UI, media scans and decoding, process/network calls, state and file changes |
| `listi_net` | Samba loading and browse filtering, GitHub tree decoding, Wikimedia Commons and Internet Archive providers and their credits preview (legacy fallback in core) | Network transport, credentials, low-level SMB sessions and handles, safe subtitle saving |
| `listi_tools` | Vendored libvterm, board lanes and geometry, working-set dispatch order, profile edit name validation and Deskbar helper sources and packaging | Window/process lifetime, board attributes, saved profile and set data, shared history services for the separate helper target |

The archive add-on adds no mandatory compressor packages. ARJ falls back to Store without the optional `arj` tool; LHA creation is offered only when `lha` and a usable `libarchive` are available.

The core retains libcurl and libssh2. Samba is a runtime requirement only of
`listi_net`; the core still needs Samba headers to compile the shared SMB
session and handle layer. That source boundary requires a separate change.
`cmd:mutool` and `cmd:pdftoppm` are requirements of `listi_inspect`, not
of the core. The vendored libvterm C objects are linked only into `listi_tools`.

## Checks

```sh
python3 ci/check-plugin-boundary.py     # local, source and package metadata only
make -C plugins/archive_extra
make -C plugins/inspect
make -C plugins/media
make -C plugins/net
make -C plugins/tools
make audit TESTS=plugin-loader         # on Haiku, requires native fixtures
make audit TESTS=working-set-selection # CLI failure notices and actual shell directory
make package                           # on Haiku, core plus five add-on HPKGs
```

The first command also runs in the existing portable check. It inspects the
files on disk, including untracked sources; it does not build, load or install
anything. Native qualification must still verify absent, rejected and valid
add-ons, package dependencies, representative UI flows and catalog linkage.
