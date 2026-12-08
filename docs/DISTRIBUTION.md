# Distribution

How Listi reaches users through HaikuDepot and direct downloads.

---

## 1. Private Header Dependencies

Listi uses two non-public Haiku APIs.  Both are common in third-party
applications and have been stable across beta releases, but they are not
covered by Haiku's public API guarantee.

### private/interface/WindowStack.h

Used in `OperationQueue.cpp` to stack copy-progress windows into a single
tab group.  This is a convenience feature; if the header breaks, the
fallback is separate progress windows (a one-line `#ifdef` guard).

### libcolumnlistview (ColumnListView)

The detail-mode file list (`FileDetails.cpp`, `FlatView.cpp`,
`SearchResultsView.cpp`, `ShelfRows.h`, `PropertiesWindow.cpp`,
`OpenWithWindow.cpp`) depends on Haiku's shared `libcolumnlistview`.
This library ships with every Haiku installation but is not a documented
public API.

**Current exposure:**

| File | Usage |
|---|---|
| `FileDetails.cpp` | Main file-list renderer, row model, drag, selection |
| `FlatView.cpp` | Flat/recursive view columns |
| `SearchResultsView.cpp` | Search-result list |
| `ShelfRows.h` | Shelf collection display |
| `PropertiesWindow.cpp` | Attribute table |
| `OpenWithWindow.cpp` | Application chooser |

**Mitigation plan (Bølge 3+):**

1. Vendor a copy of `ColumnListView` source from Haiku's repository
   under `src/vendor/columnlistview/`.  Haiku's implementation is
   MIT-licensed.
2. Build and link the vendored copy instead of the system library.
3. This eliminates the runtime dependency on the system's private
   library version while keeping the same API.
4. Until vendored: pin tested Haiku versions in CI and document the
   minimum `haiku >= r1~beta6` requirement.

### HaikuPorts policy

HaikuPorts accepts recipes with private header usage when:
- the headers are listed in the recipe comments;
- the application handles their absence or breakage gracefully;
- the maintainer commits to tracking Haiku nightlies.

The recipe in `recipes/listi-0.38.recipe` documents both dependencies.

---

## 2. Release Channels

### Stable channel (HaikuDepot)

- One release per month, tagged `v<major>.<minor>.<patch>`.
- The HaikuPorts recipe tracks stable tags only.
- Each release must pass:
  - `make test` (self-test suite)
  - `make audit-transfer` (file-operation fault injection)
  - CI benchmark gate (copy ≤1.3× `cp -a`)
  - Manual testing checklist (see review plan §4)

### Test channel (direct download)

- Built from `haiku-native` HEAD after CI passes.
- Published as `.hpkg` on the GitHub Releases page with a `-test` suffix.
- Not submitted to HaikuPorts.
- Users install with `pkgman install <url>` or drag to HaikuDepot.

### Version numbering

```
0.<minor>.<patch>          — stable release
0.<minor>.<patch>-<build>  — test build (PackageInfo internal)
```

The `PackageInfo` `version` field includes the build number for test
packages.  Stable releases use a clean three-part version.

### Release checklist

1. Update `VERSION` and `PUBLIC_PACKAGE_VERSION` in top-level `Makefile`.
2. Update `version` in `PackageInfo`.
3. Update `app_version` in `src/Listi.rdef`.
4. Tag: `git tag v<version>`.
5. Build on Haiku: `make clean && make && make package`.
6. Run full test suite.
7. Upload `.hpkg` to GitHub Releases.
8. For stable: update HaikuPorts recipe `CHECKSUM_SHA256` and `REVISION`.

---

## 3. App Signature (B1.5.3 — owner decision pending)

The current signature is `application/x-vnd.Kambuzi-Lister`.

Options:

| Signature | Pros | Cons |
|---|---|---|
| `application/x-vnd.Kambuzi-Listi` | Matches package name | Breaks existing settings files |
| `application/x-vnd.Kambuzi-Lister` | No migration needed | Historic name, not the brand |
| `application/x-vnd.Listi` | Clean, vendor-neutral | Loses Kambuzi provenance |

**Recommendation:** Keep `Kambuzi-Lister` for now.  Rename to
`Kambuzi-Listi` in the first stable release with a one-time settings
migration in `App.cpp` that reads the old path and writes to the new one.

**Decision needed:** Arne must choose the final signature before the
HaikuPorts recipe goes live, because HaikuDepot indexes by signature.

---

## 4. Package Contents

A complete `.hpkg` contains:

```
apps/Listi                              — main binary
bin/listi-paths                         — CLI path helper
lib/listi/ListiHistory                  — background history daemon
lib/listi/listi-music-lookup.py         — music recognition helper
lib/listi/listi-album-edition.py        — album edition lookup
lib/listi/listi-recording-match.py      — recording match helper
lib/listi/listi_audio_format.py         — audio format detection
lib/listi/RefreshFolderRegistration     — MIME refresh on upgrade
add-ons/Tracker/Open current folder…    — Tracker context-menu add-on
boot/post-install/register-listi-types  — MIME registration script
data/deskbar/menu/Applications/Listi    — Deskbar menu symlink
data/mime_db/application/x-vnd.kambuzi-lister  — MIME metadata
data/licenses/MIT
data/licenses/LGPL-2.1
documentation/packages/listi/           — user guide excerpts
```
