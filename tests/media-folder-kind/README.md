tone.mp4 contains a generated 0.15-second sine tone with one AAC track, no
video. It can be regenerated without external media:

    ffmpeg -f lavfi -i sine=frequency=330:sample_rate=44100:duration=0.15 -c:a aac -map_metadata -1 -flags:a +bitexact -fflags +bitexact -movflags faststart tone.mp4

The test also uses the existing H.264-only inspector-video.mp4 fixture with
a misleading .mp3 name. Both classifications require real track probing.
