# Settings and upgrades

[Workflow guide](index.md)

## Settings and older versions

The 0.31.1 naming update retains existing workspace values and settings aliases.
Saved search criteria written since 0.30 use a newer store format: 0.29 and older
cannot read it. Those versions preserve the file and disable saved-search changes;
upgrading restores access. Do not replace the store with a stale backup merely
to make an older version read it.

## Folder history order

Versions created since 0.38.0-42 follow save order even if the clock moves backward. Older versions keep their original order. Each version shows its recorded date.
