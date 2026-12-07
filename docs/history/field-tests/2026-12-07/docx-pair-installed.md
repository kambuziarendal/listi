# DOCX pair inspection on installed Haiku

Private candidate b1d4f4543b70a13c, not a release. In View → Inspect selected file pair, the installed app showed the changed proofing instruction (18 vs 21 C) with surrounding lines. For identical body text with different footers it reported matching body text, not identical documents; byte inspection found the first difference at offset 915. For a difference beyond the 64 KiB excerpt it explicitly reported the remaining text as unknown.

Independent ZIP/XML and byte reads confirmed all three outcomes. All six originals retained their contents and metadata. The directory-comparison entry point was not tested.
