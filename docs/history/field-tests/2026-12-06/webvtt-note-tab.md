# Tab-separated WebVTT comments

On Linux, the subtitle validator at c334fa61 rejected a valid CRLF file with a tab after NOTE. Private patch ef27aa45 accepted it. Five controls were unchanged: a space separator and a NOTEBOOK cue ID passed; a non-comment, a comment without a cue, and reversed timing failed. No download, save, playback or Haiku GUI test.
