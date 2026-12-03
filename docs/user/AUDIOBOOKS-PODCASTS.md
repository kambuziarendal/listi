# Audiobooks and podcasts

Open the local library folder in a panel and choose **View > Audiobooks…** or
**View > Podcasts…**. Both views scan that folder and its subfolders without
following symbolic links or crossing into mounted volumes. Network volumes are
not supported. The menu choice determines how Listi groups the files; it does
not guess their genre or subscribe to online feeds.

<a id="books"></a>

## Audiobooks

![Audiobooks and authors in the local development build](../screenshots/audiobook-view.png)

Choose an audiobook and then a part or chapter. The list uses the album title and
author tags (album artist or artist when no author is recorded). Sources in
different audiobook directories stay separate; numbered CD/disc subdirectories
belong to the parent audiobook. Without an album title, Listi uses the folder name, or
the title/filename for a standalone M4B. Unknown authors are labeled as such.
Disc and track tags order the files; names such as “Part 2” and “Part 10”
sort numerically. Readable embedded chapters appear in time order. An audiobook
without a supported chapter table remains playable as a whole file.

**Time in file** is absolute from the beginning of that file, not the
beginning of a chapter or of the whole multipart audiobook. It accepts seconds,
m:ss or h:mm:ss, optionally with milliseconds. Choose **Save bookmark** to
save that part and position and mark the audiobook in progress, even without
starting the player. Reopening the library selects the most recently updated
audiobook and restores its part and time. **Play from time** resumes there through
Haiku's installed decoder and audio output. A replaced or missing bookmarked
file is not silently treated as the original.

Ogg files can have sparse seek points. Listi locates the selected time before
sending audio to the output. When the decoder cannot supply a usable encoded
packet timestamp it counts frames from the beginning in the background. You
can pause or close the view while it is finding the position. For Vorbis and
Opus with a readable final sample boundary, playback stops at the last music
sample rather than playing encoder padding or reporting a spurious error at EOF.

While Listi plays, the position advances with the audio frames sent to the
output, so timing has audio-buffer precision. It saves about every 15 seconds,
on pause, when leaving the part, and when closing the view. Playback advances
across chapters and into the next file; the end of the last file marks the audiobook
finished. **Mark finished** and **Reset to not started** are explicit manual
alternatives. Playback outside Listi does not update these bookmarks.

## Podcasts

The shows list uses the show/album tag or the local folder name. Episodes
with ISO-style date tags appear newest first, with undated items last and
disc/track and natural filename order as tie breakers. The first unplayed
entry is selected when opening a show. **Mark played** and **Mark unplayed**
change the selected episode only. Playing an episode to the end in Listi
also marks it played; merely opening or pausing it does not.

Both modes store progress privately in the user's Haiku settings
(`Listi_listening.sqlite3`), never in media bytes or file attributes.
Audiobook and episode identities are local to their locations. Moving a collection
may require fresh bookmarks. Status changes to one view do not mark items in
the other mode. Concurrent edits to the same saved item are refused rather
than overwriting another window's progress; reopen the view to see that change.
