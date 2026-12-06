# Linked panel navigation — installed candidate, 6 December 2026

On Haiku R1 beta6 x86_64 in a VM, candidate ab778d0bfa51cfb5 (installed HPKG SHA-256: 16d80e41c5b192c5e9f0a68aea38d6a2b530288e4fe4ba67a0e1b6069841b9d5) followed matching relative directories from either panel. A missing directory left the other panel in place and showed the missing path. Return to linked roots restored both starting folders; after unlinking, each panel navigated independently.

All 19 entries in the two test trees retained their recorded identities, contents and modification times. This checks navigation, not synchronisation, physical-device performance or a released version.
