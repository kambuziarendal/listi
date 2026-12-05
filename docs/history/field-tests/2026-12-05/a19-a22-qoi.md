# QOI thumbnails and conversion — 2026-12-05

Local candidate f4816013a33b4be4 adds QOI to the thumbnail extension filter in ea99b274c6e3d7c0. Inspector and Convert here use the system Translation Kit. No product change was published.

The host reference check matched the 48 × 32 PNG and QOI fixtures pixel for pixel, including 136 transparent and 187 partially transparent pixels. It detected a one-pixel alpha change. These were fixtures, not Listi output.

The guest stopped during the build at 6.36% full memory PSI (5% limit), before candidate or QOI Translator 1.0.0-1 installation. Inspector, thumbnails, both conversion directions and the write menu without the add-on remain unverified. The guest was returned off with all 42 original storage identities unchanged.

### Installed-candidate retry — 2026-12-05

Candidate f4816013a33b4be4 compiled on Haiku. During packaging, the resource guard stopped the guest after 77.1 MiB of swap writes in five seconds (limit: 64 MiB). The candidate was not installed; no second boot was attempted.

Before the stop, the default Translation Kit roster showed no QOI reader or writer. The staged qoitranslator 1.0.0-1 package was not activated. The Listi output menu, Inspector, thumbnails and conversions in either direction remain unverified; there were no output pixels to compare.
