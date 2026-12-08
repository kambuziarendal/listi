# Settings and upgrades

[Workflow guide](index.md)

## Choose what appears directly in Files and Listi

Open **Listi > Settings…**. Under **Category**, select **Files menu**
or **Listi menu**. Check the commands you want directly in that menu. Leave a
command unchecked to keep it in its task group instead. Choose **Save** to
apply your choices across file windows and keep them for the next launch.

For example, check **Create symbolic link...** on the Files menu page and save.
It is now **Files > Create symbolic link...** instead of **Files > File tools >
Create symbolic link...**. Uncheck it and save to move it back. Its
**Command+Shift+L** shortcut works in either place. **Restore menu defaults**
resets that menu's choices; **Cancel** discards unsaved changes. If you move
Settings itself, reopen it with **Listi > Preferences > Settings…** or press **Command+comma**.

## Settings and older versions

The 0.31.1 naming update retains existing workspace values and settings aliases.
Saved search criteria written since 0.30 use a newer store format: 0.29 and older
cannot read it. Those versions preserve the file and disable saved-search changes;
upgrading restores access. Do not replace the store with a stale backup merely
to make an older version read it.

## Folder history order

Versions created since 0.38.0-42 follow save order even if the clock moves backward. Older versions keep their original order. Each version shows its recorded date.
