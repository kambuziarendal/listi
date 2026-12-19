# Local media format regression

From the repository root, use an unused absolute directory and FFmpeg with libvorbis,
libmp3lame and libopus. These tests generate synthetic inputs only; never run the
window probe on a personal media folder.

    D=/absolute/unused-directory
    python3 tests/media-format-fixtures.py /absolute/path/to/ffmpeg "$D"
    c++ -std=c++17 -Itests/support/transfer-posix -Isrc tests/media-format-matrix.cpp src/MusicTags.cpp src/AudioMetadata*.cpp -o "$D/probe"
    "$D/probe" "$D"
    c++ -std=c++17 -Isrc tests/audio-frame-duration.cpp src/MusicTags.cpp src/AudioMetadata*.cpp -o "$D/duration"
    "$D/duration" "$D"

The manifest specifies format, tag and cover flags and duration. Tagged inputs
expect Liv / Blue / North / 7. Compare embedded PNG bytes, not just picture flags.
Allow 100 ms of codec padding. Unsupported files must have empty metadata and
filename-only rows that cannot enter the music queue. The host feeds reader
results into AlbumRows and MediaTabs (including MediaIndex search); this is not
a directory scan, UI check or proof of decoding in Listi.

On Haiku link media-format-matrix.cpp in place of the app entry point against
the current Listi objects with listi_media available and an isolated profile.
Pass the fixture root; this also checks ReadPanelAlbum against the local directory.
For media-format-window.cpp omit AlbumPanel.o as well (the test includes its
implementation). Use the same root. Expect 18 UI rows in the log, each with
load time, maximum synchronous ping and PASS. This checks the album panel's
Music tab, not a separate library window or the legacy album dialog. The
library index stores searchable metadata, not decoded artwork. Only the
album panel renders the folder cover. No playback is requested by these tests.
