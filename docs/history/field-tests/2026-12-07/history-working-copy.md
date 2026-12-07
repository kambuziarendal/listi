# Restore a reviewed history entry as a working copy

On Haiku, the installed private build at revision 1861655880d8b203 distinguished a newline-only edit from a content change. Folder history reported matching displayed text for CRLF versus LF, then identified line 3 after the temperature on that line changed from 18 C to 21 C.

Restoring the saved entry under a new name produced a separate file. Independent read-back matched its bytes to the historical CRLF version, while the current file retained the newer temperature and LF endings. The history object and control file remained unchanged.

The comparison covers readable text up to 256 KiB per side. This was not a merge test or a release qualification.
