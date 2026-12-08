# Lister

A native Haiku file commander inspired by Directory Opus 5's source/destination
workflow. New MIT implementation, not a port. Preview **0.2.0**.

Two resizable panels; the bold **SOURCE** supplies files, the other is the
**DESTINATION**. Tab or click to switch roles.

- Sortable columns, multiselection, drag-copy, node monitoring
- Background copy/move/delete queue with progress, pause, cancel and
  replace/skip/abort conflict handling
- Native Trash with Tracker-compatible restore metadata
- F3 View · F4 Edit · F5 Copy · F6 Move · F7 Mkdir · F8 Trash · F9 Prefs
- Command bank, viewer, editor/terminal launch, saved preferences, dark themes

No accounts, telemetry or paid services.

## Build from source

Inside **Haiku x86_64** (beta6+):

    pkgman install haiku_devel
    make
    make test        # 29 filesystem checks
    make package     # → dist/Lister-0.2.0-1-x86_64.hpkg

Install: `pkgman install ./Lister-0.2.0-1-x86_64.hpkg`

## Documentation

[Design](docs/DESIGN.md) · [Roadmap](docs/ROADMAP.md) ·
[Verification & checksums](docs/VERIFICATION.md)
