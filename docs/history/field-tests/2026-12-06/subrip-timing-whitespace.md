# SubRip import: whitespace around the timing arrow

On Linux, seven inputs were checked against the converter and subsequent WebVTT validator from c334fa61 and a candidate patch (SHA-256 prefix 8e345d0d). The baseline rejected tab-separated and mixed-space timing arrows. Both now produce the same bytes as the standard input, preserving double spaces in dialogue. Both versions rejected missing separators, a malformed arrow, a reversed interval and invalid seconds.

This covers conversion and validation, not fetching, saving or playback on Haiku.
