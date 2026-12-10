# Plugins

Listi loads optional features as Haiku add-ons, each shipped as its own package.

## Boundary

- `src/PluginApi.h` is the whole contract: plain C types, a version number and
  one exported symbol, `listi_plugin`. No C++ object or exception crosses it.
- Every exported structure starts with magic, API version and the add-on's file
  name. Listi rejects a copy whose name does not match before reading further.
  A new add-on with its own structure leaves the version unchanged.
- An add-on package also requires the exact core build (`listi_build`), because it
  compiles in its own copies of core safety rules. Bump both together.
- Release the core and add-on packages together.
- Change `LISTI_PLUGIN_API_VERSION` and `listi_plugin_api` in `PackageInfo`
  together whenever a structure or callback changes meaning.
- Plugin code lives in `plugins/<name>/` and may include core headers. The core
  never includes from `plugins/`; `python3 ci/check-plugin-boundary.py` checks this.
- Add-ons are looked up as `add-ons/Listi/<name>` in the user non-packaged, user,
  system non-packaged and system folders. The first copy found decides.
  `LISTI_PLUGIN_DIR` replaces that search for tests and development.

## Archive writers

`listi_archive_extra` (`plugins/archive_extra/`) writes Unix ar, ARJ, CAB, LHA
and RAR5 (Store). Listi lends it staging writes, private working folders, source
snapshots and staging copies, so those safety rules stay in the core.

## Office text excerpts

`listi_inspect` (`plugins/inspect/`) reads DOCX body text, XLSX cells and PPTX
slides for the inspector and DOCX folder comparison. It receives a read-only
descriptor and returns text; it writes no files. EPUB, PDF and the photo
calendar are still part of the core.

```sh
make -C plugins/archive_extra          # build/plugins/listi_archive_extra
make -C plugins/inspect                # build/plugins/listi_inspect
make audit TESTS=plugin-loader         # absent, rejected and working add-ons
make package                           # core and add-on packages in dist/
```
