# Music, video, audiobooks and photos

[Workflow guide](index.md)

- **Play a folder:** Select a local song or video and choose [View > Play from this folder…](#folder-player). The player continues in panel order. To keep a list for later, export a playlist from Album view instead.
- **Make a playlist:** In [View > Album panel > Music > …](#albums-and-m3u8-playlists), Command-click the tracks you want and choose **Export Selected Tracks…**. The M3U8 lists them in display order and points to the original files.
- **See artist names:** In a local Details folder containing mostly audio, choose [View > Music columns (Artist, Title, Album, Track)](#music-and-mail-columns). Listi reads Haiku attributes and local tags without looking anything up online.
- **Resume an audiobook or find an episode:** Open your library folder and choose [View > Audiobooks… or View > Podcasts…](../AUDIOBOOKS-PODCASTS.md). Resume an audiobook at its saved part and time, choose an embedded chapter when available, or find unplayed episodes.
- **Find subtitles:** [Add a subtitle beside a video](#subtitles) or choose **Files > Media > Download subtitles…** to look for timed captions on Wikimedia Commons or Internet Archive.
- **Browse pictures by date:** Open a local picture folder and choose [Listi > Search > Photo calendar…](#photo-calendar). Browse by day, month or year using JPEG capture dates. Photos without a usable date appear under **Unknown**.

## Folder player

For a selected local audio or video file, use **Play** in its context menu
or the bottom action area. These shortcuts use the filename as a hint only.
**Play from this folder…** (View, Command+J) opens a small player below the active local
file panel. Double-click still opens audio or video in its default Haiku application.
The player starts with the selected media file, or the first visible one,
and continues in the displayed order without entering subfolders. Only this
explicit command checks the visible files for media tracks. A renamed file
or a file without an extension can play; a misleading extension cannot turn
audio into video or make an unreadable file playable. Use Play/Pause,
Previous, Next or the position slider. Detach opens the same controls in a
separate window; Attach returns them without restarting. Close stops playback.
Choose **Play from this folder…** again to replace the current queue. If you
choose several folders in succession, only the latest request should play.
You can close the player while the next track is being prepared.
No playlist, library or listening bookmark is saved.

When the opposite panel is showing files, **Media Mode** puts the player
there. The source folder stays available. Use **Dock** to restore the
other file panel, or **Detach** to use both file panels during playback.
If you switch the other panel to a different tool, the player returns to
the dock rather than replacing that tool. Commands that need two file
panels require both to be visible.

For video, choose **Full screen** or double-click the picture. With the
picture or player window focused, F toggles full screen, Space pauses or
resumes, and Left/Right seek ten seconds. Move the pointer to reveal the
controls over the picture. They hide after two seconds away from the bar.
Subtitles move above the controls. Press Esc or **Exit full screen** to
return to the previous view. A detached window keeps its previous size
and location. If the old panel is no longer available, the player docks.

**SRT** offers a single matching subtitle beside the video (for example,
`film.srt` for `film.mkv`). Choose **Choose SRT file…** for another local
file, including language variants such as `film.no.srt`. Nothing is selected
automatically. Use **Off** to hide the text; select the file name to show it
again. Neither action restarts playback. The selection follows the video
through seeks and view changes, but is cleared for the next clip.

Use plain SubRip text (UTF-8 with or without a BOM, or Windows-1252),
up to 2 MiB. Long lines are shortened to fit; up to four lines are shown.
If a file cannot be loaded, the previous selection stays in effect.

Outside full screen, right-click the picture and choose **Picture** to hide
it without stopping audio. Right-click the empty bar background to restore it. Video without an audio track uses its own clock. Supported formats
depend on installed Haiku codecs.

Turn off **Settings > Workflow > Allow built-in audio and video playback**
to stop the player and disable playback in Listi, including Inspector clips
and **Play from time** in spoken views. External opening, reading metadata
and manually saving bookmarks remain available.

## Albums and M3U8 playlists

Open a local music folder and choose **View > Album panel > Music > …**. The window
groups local music tracks by album and disc, then orders them by track
number. It also reads immediate disc folders such as `CD1` or `Disc 2`.
It uses accepted recognition choices, stored Haiku fields and local tags;
opening the window never looks up an album online or changes a track. Local cover artwork,
year and playing time are shown when available. An untagged track keeps its
filename, and an incomplete album total is labeled as known time.
Listi reads native FLAC metadata even after a leading ID3v2 tag. For local
JPEG and PNG covers it tries the sidecar first, then embedded artwork if
the sidecar cannot be displayed. Limits are 8 MiB and 12 megapixels per
image. Album view distinguishes missing, oversized, unsupported and
undecodable artwork.

The local checks use only the files in this folder and its disc folders:

- Each named album compares its **album artist** tags, not the performers of
  individual songs. Two different known values are shown as inconsistent.
  Untagged values are unknown, not disagreements.
- Each identified disc shows numbers skipped **between its locally numbered
  tracks**. For example, 1 and 4 leave the local gap 2-3. Unnumbered tracks
  are counted separately and might account for a gap. An unknown album or
  disc cannot be checked reliably. Neither a gap nor a continuous sequence
  says whether the release is complete.
- **Local cover** describes artwork for the open folder: a recognized cover
  file at its root or embedded artwork from the tracks. “Not found” means
  the local reader found none; “could not display” means it found a cover
  candidate but no usable image. The check does not fetch, write or set artwork.

Album view, Music columns and **Rename from tags** use these local readers:

| Files | Embedded metadata | Embedded cover |
| --- | --- | --- |
| MP3 | ID3v1/v2 | ID3 picture |
| FLAC | Vorbis comments, STREAMINFO duration | FLAC picture |
| Ogg Vorbis (.ogg, .oga) and Ogg Opus (.opus, .ogg, .oga) | Vorbis comments or OpusTags; codec identified from the stream | METADATA_BLOCK_PICTURE |
| M4A | Common iTunes title, artist, album, album artist, track, disc and date atoms | JPEG/PNG in covr |
| AAC (.aac) | ADTS stream; ID3 fields if present, otherwise names and Haiku fields only | ID3 picture if present |
| WAV | RIFF/WAVE INFO title, artist, product (album), track and date when present | No embedded cover; sidecar only |

The reader does not invent a title or playing time. Untagged files may still
have accepted recognition data or Haiku attributes. Album view skips invalid
new-format containers and uses Haiku’s installed media readers for duration
when the local reader cannot supply it. For M4B chapters, listening bookmarks
and played episodes, see [Audiobooks and Podcasts](../AUDIOBOOKS-PODCASTS.md).

**Compare edition** is a separate online check. First use **Choose edition…**
(or **Recognize music…** in the file browser), look up the local recordings,
select the exact release and click **Use selection**. The album window shows
its MusicBrainz release ID, not the release group. A title alone, an individual
recording choice or an older saved choice without an ID does not identify an
edition. If the folder mixes accepted releases, choose one before comparing.

Click **Compare edition** to request the selected release’s track list.
Missing entries are grouped by disc. Listi needs a complete edition list and
a unique release-track match for every local file; uncertain matches and
service errors do not count as missing tracks. To compare another edition,
use **Choose edition…** again; accepting it clears the previous result.
Local numbering checks remain available offline.

Local artwork is shown first. **Look up cover…** explicitly requests the
selected release’s Cover Art Archive image as well as its track list. A
returned image is a temporary preview; nothing is written to the music,
its attributes or the folder icon. Changing the accepted edition restores
the local view and does not trigger a network request.

Click a track, then Command-click to select other, nonadjacent tracks.
**Export Selected Tracks…** writes a UTF-8 M3U8 playlist with those tracks
in display order, not click order. Its absolute paths still work if you move
the playlist, but not if you move the music. Pick a new filename: canceling
writes nothing, and even confirming replacement cannot overwrite an existing
file. A changed track or a path that cannot fit on a UTF-8 line is rejected.

## Music and mail columns

Two **View** commands offer columns suited to the current local Details
panel. Neither applies automatically:

- **Music columns (Artist, Title, Album, Track)** is in the main View menu
  and the panel's View selector. Use it in a local Details folder where more
  than half the directly listed regular files are audio. Files with the supported music extensions
  do not need a stored MIME type. Listi first uses the typed Haiku fields
  `Audio:Artist`, `Media:Title`, `Audio:Album` and `Audio:Track`, then fills
  missing fields from supported local tags. Missing values stay
  blank. Browsing and showing these columns never contacts a music service.
- **Mail columns (Sender, Subject, Date)** uses the same majority rule for
  `text/x-email`, `text/x-partial-email` and `message/rfc822` combined.
  Sender and Subject are the stored strings `MAIL:from` and `MAIL:subject`.
  Date is the message timestamp `MAIL:when` (type `TIME`, signed 32- or
  64-bit seconds). It displays in local time and sorts by the original
  timestamp. Listi does not parse message headers or use file modification
  time as a substitute. An RFC822 file without attributes has blank cells.

Both suggestions use the full directory listing, not just the filtered rows.
An empty folder or a tie does not qualify. Folders and links do not count.
Existing custom columns keep their position, width and sort order. Music
fields are additional display columns. The mail preset shares the four
attribute slots with custom columns. Select the preset again to remove it.
Leaving the folder or choosing a new custom attribute removes the preset.
The other panel and saved workspace profiles are unchanged.

## Compare recordings and identify music

To compare local recordings without a network lookup, right-click tracks in different
supported formats, or one folder containing them, and choose **Find possible
recording matches…**. Listi compares the tracks directly inside the folder
(up to 256). It reuses fingerprints from earlier comparisons while the files
are unchanged and Listi is running. For other files this action runs local
Chromaprint (`fpcalc`) through Python 3. It samples up to the first two
minutes and checks duration. The decoder must support the stream: two Vorbis
files named .ogg and .oga are not a cross-format pair, while Vorbis and Opus
can be compared even if both use .ogg. Short, repetitive or unreadable audio may have
no usable fingerprint; those tracks are listed separately. A pair is a
possible recording of the same performance, not proof of byte equality.
The results offer no delete action and do not change the files.

To identify music without usable tags, right-click one or more supported local
music files, or one album folder, and choose **Recognize music…**. An album
lookup uses its directly contained tracks, not subfolders (up to 256 tracks).
Register your own [AcoustID application](https://acoustid.org/new-application)
and enter its key in the dialog. A personal user key is optional; keys stay
in memory until Listi quits. Choose **Look up** to start. Online recognition
requires Python 3 and the **chromaprint** package (provides `fpcalc`); neither
is needed to read tags already present in your files. If a selected stream
cannot be decoded, select the playable tracks and retry.
Listi sends an acoustic fingerprint and duration to AcoustID, not audio files
or filenames; release details come from MusicBrainz. Cancel to discard the
lookup, or inspect the available recordings and editions and apply your
choice. Choosing a release shows the corresponding track titles and numbers
in Details. Accepted matches are kept in Listi's private settings, bound to
the original files; they take precedence for the fields they supply. Neither
recognition nor showing the columns writes music tags or BFS attributes.

To share selected fields with Tracker, reopen **Recognize music…** on one
local BFS track whose match you have already accepted. Choose **Write accepted
fields…**. This needs no new lookup. Compare each stored value with the
accepted value, check only the changes you want (none start checked), then
choose **Write selected fields**. Artist, title and album are written as text
(`Audio:Artist`, `Media:Title`, `Audio:Album`); `Audio:Track` is a signed
32-bit integer. Fields with incompatible types are left alone. Cancel leaves
the file untouched. A read-only volume cannot be written. If the file or choice
changes after preview, reopen it to review the current values. If a write stops
partway through, the dialog reports how many fields were confirmed. The audio
data, embedded tags and filename are never edited by this action.

## Label a local media folder

Open the folder in the active Files panel and choose **Files > Media > Media type of
current folder…**. Listi checks the files when you ask, not while you browse.
If Haiku recognizes every file as audio, choose **Music**, **Podcast** or
**Audiobook** yourself. If every file contains video, choose **Video**.
The choice is about the folder, not the genre of its tracks. An audio-only
MP4 counts as audio if the installed reader recognizes its tracks.

For a folder of EPUB books, choose **Ebook** instead of **Audiobook**.
Listi checks the EPUB ZIP, package and reading order, not the filename or
title. Recognition needs the local libarchive and Expat readers. Encrypted
books, archives over 256 MiB and unsupported packages are not offered. A folder mixing
an EPUB with a spoken recording cannot be labeled **Ebook** or **Audiobook**. Nothing is
marked automatically. To read an EPUB, reopen the folder type command,
select a title and choose **Open in Inspector**. **Audiobook** opens the
listening library instead. Neither choice changes normal file double-clicks.

**Video** is a general label, including for personal recordings. Choose
**Movies** or **Series** only if you want that meaning. These two choices
also allow companions matched to a video's name, such as `Title.en.srt`
or `Title.nfo`. A subtitle, cover or filename on its own is not evidence
that the folder's files are videos.

All direct entries count, including hidden ones. An empty folder, a mix of
audio and video, an unrecognized or unrelated file, a symbolic link or a
subfolder prevents a new label. Listi does not follow links or descend.
Only writable folders on local BFS can be marked.

The choice is saved as the folder's `Listi:MediaFolderKind` attribute.
Reopen the same command to see the saved label, open a corresponding audio
view, or choose **Remove label**. Listi leaves an unrecognized attribute
value alone. No label changes what happens when you double-click a file.

If the browser includes the media organizer, the saved **Movies** or
**Series** label offers a button to open it for this folder. **Video** does
not enable that button. No organizer opens just because you enter the folder.

The active Files panel can show a yellow suggestion based on local names:
for example, several numbered episodes of the same show, a video with a
matching subtitle, or several music files. A lone MP4 is not a reason to
suggest a movie. Browsing does not decode videos for this check, write a
label or open an organizer. **Edit folder tags…** opens the content check;
you still choose the label. **Dismiss** hides the suggestion for that
folder without changing it. To switch off the strip everywhere, clear
**Settings > Workflow > Show media folder suggestions**.

## Photo calendar

Install the optional `listi_inspect` package. In a local picture folder, choose
**Listi > Search > Photo calendar…**. Group by Day,
Month or Year, then choose a date and a filename to see its image. The calendar
reads this folder only. It uses the JPEG EXIF capture date, not the file's
modification time; images without a valid capture date appear under **Unknown**.

Choose **Listi > Search > Photo calendar including subfolders…** to include images in
nested folders. Entries show paths relative to the starting folder, so files
with the same name in different folders remain distinct. The calendar does not
follow symbolic links or change the source files.

## Organize media

Choose **Files > Media > Organize media…** in a local folder, including a mixed one.
Preview all media, just movies, or just series. Nothing changes until **Apply**.

- **Group by BFS attribute** shows files grouped by `Listi:MediaGroup`.
  Apply adds only missing string attributes; existing values and unrelated
  attributes stay intact. No file changes name or location.
- **Collect into folders** shows each old name and proposed target. For example,
  `Island.S02E03.mp4` and `Island.S02E03.nb-NO.srt` go into
  `Island - Season 02/` as `Island - S02E03.mp4` and
  `Island - S02E03.nb-NO.srt`. A movie needs an explicit trailing year;
  MP3 naming needs artist, album, track and title. Only exact-stem SRT, VTT
  and ASS files, optionally with a language suffix, follow a unique video.
  Unknown files, directories and links are not collected.

Collect makes exclusive copies and keeps the confirmed originals in Haiku
Trash. Allow space for the copies. An occupied target or stale preview is
not permission to replace anything. After a partial result, inspect the
reported destinations and Trash before previewing again.

## Subtitles

To add subtitles yourself, put the file beside the video. For example,
`Island.S02E03.nb.srt` belongs next to `Island.S02E03.mp4`. SRT, VTT and ASS
are recognized; a subtitle that could belong to more than one video stays put.

For a public film with timed captions, select one local video and choose
**Files > Media > Download subtitles…**. Enter a language code and choose a source:

- **Wikimedia Commons:** enter a public file title or find titles by prefix.
  For example, try `Sintel` and `nb` (Norwegian Bokmål), then select
  `Sintel movie 4K.webm`.
- **Internet Archive:** search by film title, select the edition by title and item ID,
  then find its tracks and select an original SRT or VTT in your language.
  If you already know the public item ID, you can skip the title search. For
  example, search for `Sintel`, choose `sintel_esp`, then select `sintel_es.srt` for the Spanish track.

Choose **Download** to check the timed text, then **Save subtitle** to create
the displayed `Video.language.vtt` beside the video without replacing an
existing file. The VTT includes the source and any supplied credits or rights information.
A missing license is not a grant of reuse rights. See [Internet Archive’s terms](https://archive.org/about/terms.php).
Only the public lookup fields and track selection are sent, never the local video, its name,
path or hash. Neither source covers every film or cut; check sync in your player.

## Album panel (private preview)

With the media add-on loaded, open a local folder and click **Media Mode** beside the panel status
(or choose **View → Album panel**). Use **Back to folder** to return to the
original file list. This is independent of docking or closing the player.

The folder tree starts visible when space permits. Use **Hide tree** or
**Show tree** and drag the divider. Each side remembers visibility and width
separately. A narrow panel temporarily hides the tree without changing that
choice. Each tab can browse a different folder on the same volume while the
panel is open. Library mode hides the tree until you return to folder browsing.
The panel replaces the file list temporarily. Filter by title, artist or album.
The sort button cycles through track order, title, artist and album. Select a row
and choose **Play** or double-click it. Embedded playback must be enabled.
The queue starts at the selected track and keeps the displayed order at that
moment. Later filtering does not change that queue. The arrow follows the active
track while it remains visible. Use **Back to folder** to return to files, or the player's own
close button to stop playback. Use **…** in the current Music folder for edition checks and playlist export. This opens tools for the whole folder, not a filtered list.

The left column shows local artwork when available. Tracks can be selected
before the image finishes decoding. The heading uses the folder name when
album tags disagree or are missing. Only a shared album artist (or shared
track artist) is shown. Filtering does not change these folder details.

The four tabs start from the folder you opened. **Music** reads the local album,
**Audiobooks** and **Podcasts** read the selected folder and its local subfolders
on demand, and **Film** lists verified video files in this folder. The separate
Film browser retains its tree and thumbnails. Use the separate audiobook and
podcast windows for chapter navigation, listening marks and played status;
the panel plays whole files, not individual chapters.

Each tab remembers its own filter, order and file selection while the panel
is open. Switching tabs leaves the current playback queue alone. In a narrow
panel the tabs wrap into two rows and the details column is hidden. If the
volume disconnects, previously loaded lists stay available for reading only:
Play is disabled and no new scan starts. Reopen the folder explicitly for a
fresh session. Opening a folder does not automatically save its contents.

**Library** browses the current tab's loaded metadata by artist, album and
track. It has its own filter and sort order. It never starts playback or
mounts a volume. Toggle it off to restore the tab's previous selection.
In **Library**, choose **Save list** to keep a snapshot of the entire loaded
tab, not just matching rows. **Saved** searches snapshots from multiple folders
of this media type. The list number distinguishes identical folder names.
Choose **Current** to return. Snapshots contain folder names, track titles
(including filename fallbacks), artist, album, disc, track and duration.
They are stored in the local settings database Listi_media_lists_v1.sqlite3,
not in media folders. They have no playback links or artwork, never open
the original folders and are not refreshed automatically. Changed lists
are separate snapshots. Limits per type: 5,000 rows and 4 MiB of text.
Wait for **List saved** before leaving the tab. If interrupted, check
**Saved** before retrying. There is no removal command in this prototype.

In Music, M4B is a whole file; WMA, APE, WavPack and AIFF are filename-only
entries, skipped by the playback queue. A missing duration is not zero time.

For audio, **Mini player** opens a compact titled window with the current
position and local artwork if already available at Play. Expand it in place
or choose **Attach** to return to the dock. Stack & Tile is controlled by
Haiku; Listi never groups other applications automatically.
