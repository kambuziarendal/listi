# Comparing DOCX body-text excerpts: host test, 6 December 2026

A read-only prototype used Listi's existing `ReadDocxExcerpt` from source `c334fa61b0646d9e` and compared the extracted text by line. All seven synthetic document pairs passed on Linux. In a pair with an inserted line, the first difference was on line 2; showing the preceding line and the next line on each side made the insertion visible. These are line numbers in the excerpt, not page or paragraph numbers in Word.

The tests distinguished three cases that could otherwise look like a match. Two different packages with the same complete body-text excerpt were reported as equal *text*, not identical documents. When the first 65,536 bytes of extracted text matched but the unseen tails differed, the result was *unknown*. Malformed XML returned an extraction error, not two empty matching texts. Other pairs covered a changed line, Unicode text encoded with XML character references, and an inline line break versus a paragraph boundary.

This was an AI-assisted host test with the actual reader and a comparison prototype. No installed package, menu action, formatting comparison or document edit was tested.
