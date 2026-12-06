# Quoted CSV and TSV conversion: host test, 6 December 2026

A standalone C++17 prototype converted comma-separated text to quoted tab-separated text and back. The check compared the resulting rows and fields, not the spelling of the output: a tab inside a quoted cell must remain part of that cell. All 428 valid conversions matched an independent Python `csv` reader. Fourteen malformed inputs were rejected. In each direction, a negative control showed that simply replacing the separator changes the data.

The cases covered quoted separators, doubled quotes, Unicode text, trailing empty fields, embedded newlines and a field larger than 128 KiB. The converter streams without buffering a whole field. It normalizes record endings to LF but preserves line breaks inside quoted fields and whether the final record was terminated. The tested dialect assumes UTF-8 without a byte-order mark; it does not validate the encoding or infer the delimiter.

This was an AI-assisted prototype tested on Linux, not a feature tested in an installed Listi package. A late syntax error can leave a prefix on the output stream. Integration must keep that partial output out of the final filename and leave an existing destination untouched; neither behavior was tested here.
