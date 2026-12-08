# Keyboard shortcuts

These are Listi’s file-window shortcuts on Haiku. **Command** means the key Haiku uses as its Command modifier. With text or a terminal focused, editing and terminal keys take precedence. An unavailable menu action does not become available through its shortcut.

[Choose which Files and Listi actions appear directly in each menu](guide/settings-and-upgrades.md#choose-what-appears-directly-in-files-and-listi). Moving an action does not change its shortcut.

## Files menu

| Shortcut | Action |
| --- | --- |
| Command+Shift+N | New window |
| Command+Z | Undo file action |
| Command+Shift+Z | Redo file action |
| Command+C | Copy |
| Command+X | Cut |
| Command+V | Paste into active folder |
| Command+Shift+V | View |
| Command+E | Edit |
| Command+Shift+C | Copy to other panel |
| Command+M | Move to other panel |
| Command+R | Rename (default). Choose another listed combination in **Listi > Settings… > Workflow > Rename shortcut**. |
| Command+N | New folder |
| Delete (local file list), or Command+D | Move the selection to Trash |
| Shift+Delete (local, SFTP or SMB file list) | Delete the selection permanently; confirmation required |
| Command+Shift+O | Open with... |
| Command+Shift+Y | Add to Shelf |
| Command+Shift+D | Files and folders > Duplicate... |
| Command+Shift+L | File tools > Create symbolic link... |
| Command+Shift+B | Archives > Create archive... |
| Command+Shift+E | Archives > Extract to folder... |
| Command+Shift+I | Properties... |
| Command+W | Close window |
| Command+Q | Quit Listi |

## Select menu

| Shortcut | Action |
| --- | --- |
| Command+A | All |
| Command+Shift+A | None |
| Command+I | Invert |

## View menu

| Shortcut | Action |
| --- | --- |
| Command+Shift+K | Command palette… |
| Command+P | Inspector panel |
| Command+Shift+P | Quick view |

## Listi menu

| Shortcut | Action |
| --- | --- |
| Command+S | Switch panel |
| Command+Shift+S | Same folder in other panel |
| Command+K | Connect to server... |
| Command+L | Refresh |
| Command+F | Filter names |
| Command+Shift+F | Find files... |
| Command+T | Terminal here > Active lister |
| Command+Shift+T | Terminal here > Detached Listi CLI |
| Command+O | Operations |
| Command+, | Settings… |

## Browsing in a file panel

| Shortcut | Action |
| --- | --- |
| Command+[ / Command+] | Go back / forward in this panel’s history |
| Command+Option+T / Command+Option+W | Open / close a folder tab |
| Command+Option+[ / Command+Option+] | Previous / next folder tab |
| Command+Shift+U | Show Recently modified in the active panel |
| Command+Option+F | Go > Find file by name… |
| Backspace / Enter | Go up to the parent / open the focused item |
| Tab | Switch panels in a two-panel workspace |
| Space | Toggle the focused entry’s selection |
| Arrows / Shift+arrows | Move the focus / extend the selection in icon views |
| Home / End | Move to the beginning / end in icon views |
| Escape | Clear the focused name filter or leave a selection preview |
| Hold F3 | Peek inside the local folder under the pointer; release to dismiss |
| F5 / F6 | Copy / move the selection to the other panel |
| F7 / F8 | New folder / move to Trash |

The function keys require **Listi > Settings… > Workflow > Commander shortcuts** and file-list focus. They use the same confirmation rules as the menu. To see hints after mouse actions, turn on **Show keyboard shortcuts after mouse actions** in the same settings.

## Editing local text

| Shortcut | Action when editing |
| --- | --- |
| Command+S / Command+W | Save / close the editor |
| Command+Z / Command+Shift+Z | Undo / redo a text change, not a file operation |
| Command+A | Select all text |
| Command+X / Command+C / Command+V | Cut / copy / paste text |
| Command+F / Command+G | Find and replace / find next |
| Command+L | Go to line |

## Terminal

| Shortcut | Action with terminal focus |
| --- | --- |
| Command+C / Command+V | Copy the selected terminal text / paste into the shell |
| Shift+Page Up / Shift+Page Down | Scroll one page through terminal history |
| Command+W in the detached CLI window | Dock the session again without ending the shell |

[Workflow guide](guide/index.md)
