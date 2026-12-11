# Windows, layouts and tabs

[Workflow guide](index.md)

## Window names and layouts

Open **View > Command palette…** (Command+Shift+K) to search enabled menu
actions, saved places, the active panel’s recent folders and named working
sets together. Type part of a name or path, use ↑ or ↓ and press Enter.
Folders open in the active panel. Actions use the normal menu flow; a
working set opens its usual preview for confirmation. Esc cancels.

The file window title follows the active folder. Use **Window > Name window…**
for a role such as “Invoices”; the name stays put while you navigate. **Use
folder name** restores the automatic title. Neither choice changes the source
or destination of a file operation.

**Window > Open windows…** lists the file manager, detached Listi CLIs, editors
and standalone previews. Select a row to see its full location, rename it or
activate it. Equal names are allowed; the number identifies that open window.
A CLI shows where its shell started, not the shell’s current directory. Docking
a CLI removes its floating window from the list without stopping the shell.
Names normally last for the life of the window. To reuse a layout, choose
**Window > Save working set…**, name it and select the file windows to include.
**Open working set…** previews the number of windows and their active panel locations before opening them. It adds new windows with their saved names, positions,
layouts and folder tabs. Each local tab restores its sort field and direction.
When Details was sorted by a custom attribute, Listi reopens that column by
name; an older set with only an unnamed custom slot falls back to Name.
Each tab restores its own selection after its listing completes.
Missing entries stay unselected. Local files are matched by identity, archive members
require the saved archive version, and server entries are matched by their listed paths.
Older sets without selections still open normally. If only some windows were queued,
retry in the same dialog to open just the remaining ones. Opening a set does not close other windows, launch
shells, repeat file operations or overwrite the saved set. If a folder is
unavailable, reconnect its volume and reload, or enter another location.

Select local files and choose **Files > Transfer and clipboard > Copy to window…** to copy to the
active file panel of another window. The chooser shows each window's name,
ID and current writable local folder. Navigation after ordering the copy
does not redirect it. Search results and virtual locations are not destinations.

The 6731 test package and earlier use other layout names, and the screenshots below show them: Einn is now Single, Askr is Tree, Tvískipt is Dual and Smiðja is Workbench.

On a fresh installation, the optional setup previews **Single**, **Tree**,
**Dual** and **Workbench**. Choose visible tools and whether explicit external
folder requests should open windows, add tabs or ask each time. Navigation
within a panel is unchanged. **Apply setup** saves the choices; **Skip** or
**Cancel** keeps the current settings. Reopen the setup through **Help > Layout
introduction…**. Existing preferences are not reset on upgrade.

Opening **Single**, switching to it, or detaching a tab to it gives you a compact single-panel window. Resize it normally. Switching back in the same window restores the previous multi-panel frame. To save versions while Listi is closed, see [automatic folder history](folder-history.md#automatic-folder-history-optional). The helper remains off until you enable it in its settings.

## Choose a workspace

Switch under **View > Workspace**. The examples below use the same project folders so you can compare what changes.

![Single showing the three files in Field notes](../../screenshots/workspace-einn.png)

*Single: use a single list when you only need one folder.*

![Tree with Field notes selected in the folder tree beside its file list](../../screenshots/askr.png)

*Tree: switch between branches in the tree without losing sight of the project hierarchy.*

![Dual with Field notes on the left and Publication on the right](../../screenshots/tviskipt.png)

*Dual: keep source and destination in view. Here the Copy button names Publication as the destination.*

[![Workbench with the src folder tree, tests in Flat View, a C++ header open for editing, two docked terminals and a Shelf title tab](../../screenshots/smidja.png)](../../screenshots/smidja.png)

*Workbench at work on Listi itself: browse src on the left, scan tests in Flat View and edit the selected header in the Inspector. The terminals are open in src and tests; the Shelf shares the window stack. Select the image to see all 2560 × 1440 pixels.*

## Folder tabs

Each file panel has its own folder tabs, separate from the Files, Search and Preview tools in Workbench. **Window > Folder tabs** opens a new tab in the selected folder (otherwise here), duplicates a tab with its current state, renames or moves it, closes it, or reopens the last tab closed in that panel. A single tab stays hidden unless **Always show folder tabs** is selected or the last closed tab can be reopened from the strip. The last file tab cannot be closed on its own; close the window instead.

Click a tab name to switch to it, or click its **×** to close that tab without switching first. The **…** menu shows tabs that do not fit and lets you reopen the last closed tab.

![Field notes and Publication tabs below the menu in one file window](../../screenshots/tabs.png)

*Click Field notes to return to the other folder in this panel. These tabs switch folders, not windows.*

While browsing files, use **Command+Option+T** for a new tab, **Command+Option+[** and **Command+Option+]** to cycle, and **Command+Option+W** to close a tab. Command+T and Command+Shift+T still open the terminal. The tab strip is for navigation, not a file-drop target: drop onto the file view of a real folder. Switching tabs does not redirect an already queued copy.

**Window > Detach tab to Single window** opens a compact single-panel window and moves the active tab, including its navigation history, filter, view and selection. If you detach the only tab, the original panel opens your home folder. The new window keeps its own queue and uses session-local layout preferences; its layout does not change the initial browser’s saved workspace. Right-click a folder tab to detach that specific tab or move it to the opposite file panel. **Window > Move tab to window** moves the active tab into the active file panel of the window you choose. The source window stays open, including any jobs running there. The CLI label identifies its owning tab; when you move that tab its CLI follows it without restarting the shell. A running file operation and the other panel’s CLI stay in the original window. You can switch the detached window from Single to any other workspace. Closing the original window does not close a detached file window. Tabs belong to the current session unless you explicitly save their window in a working set.

## Independent file windows

Choose **Files > Windows > New window** (Command+Shift+N) to browse the active folder in another native window. The new browser uses the saved workspace layout and starts its own history, selection, filter and operation queue; Command+N still creates a folder. Choose **Files > Windows > Open in new window** to start in the selected folder. The windows can show the same location, and Haiku’s usual Stack & Tile controls work on them.

Right-click a folder and choose **Open in > New tab** to make that folder the active tab in the panel you clicked. Your original tab stays open and the other panel does not change. Choose **Open in > New window** for a separate window, or **Open** to use the current tab.

![Field notes and Publication window title tabs sharing one frame](../../screenshots/stack.png)

*Stack: use Haiku’s title tabs above the menu to bring either independent Listi window to the front.*

![Two Listi windows tiled side by side, each with its own title and menus](../../screenshots/tile.png)

*Tile: keep both windows visible. Unlike Dual, each side is a separate browser with its own operation queue.*

From Terminal, use `/boot/system/apps/Listi --new-window [directory]`. Without a directory it opens the default location. In Preferences, the separate-window launch option controls whether launching Listi again from Tracker or Deskbar opens a browser; selecting an existing window only activates it.

To have other applications open folders in Listi, choose **Listi** under
**FileTypes > Folder > Preferred application**. Installing Listi does not
change your current choice. Select **Tracker** there to switch back. This
setting applies when an application asks Haiku which app should open a folder;
it does not replace the desktop or redirect requests sent directly to Tracker.

**Close window** (Command+W) closes that browser; **Quit Listi** (Command+Q) requests application-wide shutdown. Close a browser’s CLI sessions and finish or cancel its file operations first. Closing the last browser normally quits Listi. Additional browsers keep layout changes for the session; global preferences, Places, and saved searches are shared.

## Custom workspaces

Open **View > Workspace > Customize workspace…**, or go straight to **Modules** with **Listi > Settings > Workspaces > Customize current workspace layout…**. The four built-in presets
still work without changing any settings.

- **Action buttons:** remove buttons you rarely use and move the others into
  your preferred order. Removing a button does not remove its menu command
  or keyboard shortcut.
- **Toolbars:** **File actions** is the default bar. You can also create named bars
  with built-in commands and your own saved selection actions. For example,
  select **File actions**, choose **Between panels** and click **Update toolbar**.
  Click **New toolbar** to start with a blank name and no buttons. Enter **Foto**,
  choose **Top**, then pick a command and click **Add button** for each button
  you want. **Create toolbar** adds Foto to the workspace draft; **Cancel new
  toolbar** leaves File actions unchanged. Click **Save** to apply the draft.
  An optional button label belongs only to that occurrence. **Move to toolbar** preserves its identity; removing a
  button does not delete its command. Use **Earlier** and **Later** to change
  order without dragging. Top, bottom, left, right and between are available;
  between uses the bottom in a single-panel workspace.
- **Selection action:** use **New action** and **Keep in draft** to configure
  multiple programs, then place them on the **Toolbars** tab. Profiles store
  placement, not executable paths. Unknown actions cannot launch. **Save**
  applies the draft; **Cancel** discards it. Reset restores the standard bank
  without deleting your profiles or private actions.
- **Modules:** place the button bank and command line above or below the panels,
  position the folder trees and name filters, or move the preview before or
  after the file panels. Arrange the panels side by side or vertically. The
  preset still determines which tools are available. Enable compact buttons
  to reflow the bank in a narrow window; turn the option off to keep the
  standard grid. Resizing does not choose another folder or file view. Stacked
  panels with a preview and both toolbars need more vertical space; side-by-side
  panels are a better fit for shorter screens.
- **Tree and Workbench sidebars:** right-click a sidebar or open **Sidebar** in the
  panel's display menu to choose **File tree**, **Shortcuts**, **Shortcuts
  above tree**, **Shelf**, **Recent folders**, or **Hide sidebar**. To bring a hidden sidebar back
  in its last mode, right-click an empty area of the file panel and choose
  **Show sidebar**. Choices are remembered separately for each sidebar.
  **Recent folders** lists successful visits in this panel during the current session, most recent first by default. Choose **Most visited first** to rank these folders by visit count instead. Click a location to return to it.
  Right-click a folder in the file panel or tree and choose **Add to shortcuts…**.
  Right-click a shortcut in the sidebar and choose **Remove shortcut**, or
  right-click it under **Go > Places**. Both use the same saved destinations.
  The **Shelf** sidebar shows the same references as the Shelf window. Drop
  files onto it, or right-click to add the selected files, remove a reference
  or open the Shelf window for transfer, archive and collection actions.
- **Workbench preview:** select a file to inspect an image, plain text, source
  code, Markdown or HTML source, a PDF or EPUB page, or audio/video supported by the
  installed decoders. Use the page buttons for PDF and EPUB or **Play preview** for a
  media sample of up to 15 seconds. Selecting media does not start playback.
- **Profiles:** name the current draft and choose **Create**. Later, select a
  profile and choose **Load** to use it or **Update** to replace its saved
  layout. Profiles remember layout, not open directories or selected files.

**Save** applies the draft and its profile changes together. **Cancel** or Escape
discards both. **Reset layout**, followed by **Save**, restores the standard layout
without deleting named profiles, folder-specific views, colors or application
choices.

## Commander shortcuts

Select a local folder and choose **Listi > Panels and folders > Peek inside folder…**; close the preview with Escape or its close button. With Commander shortcuts enabled and the file list focused, point at a local folder and hold **F3** to peek at up to 12 immediate entries. Release F3 to dismiss the preview without navigating, selecting the folder or moving the list. Folder links are not followed.

Peek shows a small album cover beside that same list when it finds usable local
artwork. It checks cover, folder and front images before supported embedded
art (see [supported album formats](music-and-media.md#albums-and-m3u8-playlists)), including tracks in numbered disc folders. For a quick preview it
examines at most 512 entries, eight sidecar candidates and eight audio files.
If the album window explicitly fetched an edition cover earlier in this Listi
session, Peek can reuse the last such image for the same folder only when all
its local tracks still match the same saved release. Otherwise it shows just
the list. Folder peek never looks up artwork online, changes a folder icon or writes to
the files.

To learn keyboard equivalents, enable **Show keyboard shortcuts after mouse actions** in
**Listi > Settings… > Workflow**. A short hint appears in the browser after you click a
supported command with a shortcut. It does not take focus. The option is off by default.

Enable **Commander shortcuts (F3, F5 to F8)** in **Listi > Settings… > Workflow**.
In the focused file list, F5 copies to the other panel, F6 moves to the other
panel, F7 opens the new-folder prompt, and F8 opens the normal **Move to
Trash** flow. The same selection, destination and confirmation rules apply as
for the Files menu. The option is off by default and leaves modified keys,
text fields and focused terminals unchanged.
