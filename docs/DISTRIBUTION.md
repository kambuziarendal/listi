# Distribution

Where Listi can be downloaded from today, and what packaging it for a software
repository would involve. This describes the source tree; a published package
has its own release record.

## Current channels

- [GitHub releases](https://github.com/kambuziarendal/listi/releases) hold the
  tagged packages.
- The [test package guide](https://github.com/kambuziarendal/listi/blob/haiku-native/testing/README.md)
  lists test builds and their checksums. A test build is not a release.

Listi is not in HaikuDepot or HaikuPorts, and the repository does not contain a
HaikuPorts recipe yet. See [package qualification](development/RELEASE.md) for
how a package is built and checked.

## Packages built by `make package`

| Package | Contents |
| --- | --- |
| `listi` | Application, `listi-paths`, helpers, Tracker add-on and documentation |
| `listi_archive_extra` | Optional archive writers |
| `listi_inspect` | Optional Office text previews |

The [plugin notes](development/PLUGINS.md) describe the two add-ons.

## Optional tools

These are not installation requirements. Listi names the missing package when
a feature needs one.

| Feature | Install |
| --- | --- |
| SMB shares | `pkgman install samba4` |
| PDF page preview | `pkgman install cmd:pdftoppm` |
| EPUB page preview | `pkgman install mupdf_tools` |

## Private Haiku headers

The build uses headers outside Haiku's public API, so a new Haiku revision can
break compilation or behavior. A future recipe has to account for them.

| Headers | Used for |
| --- | --- |
| `interface/ColumnListView.h`, `interface/ColumnTypes.h` | Column lists, including the details view (`libcolumnlistview` is linked statically) |
| `interface/WindowStack.h` | Detecting stacked windows |
| `storage/DiskDevice*.h` | Disk and volume information |
| `shared/Json.h`, `shared/JsonMessageWriter.h`, `shared/StringForSize.h` | JSON parsing and size labels |
