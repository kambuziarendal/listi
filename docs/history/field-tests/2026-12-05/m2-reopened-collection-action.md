# Saved file action on a reopened collection — 2026-12-05

Installed Haiku candidate `baf5736925ca9237` passed. Three search hits named Note.txt were saved as a collection. After a normal quit and manual reopen, invoking the saved Files action without reselecting rows delivered one message containing Plain/Note.txt followed by Ridge/Note.txt. Neither the third hit nor the selected file in the ordinary folder tab reached the receiver. All five fixture files remained unchanged.

In baseline `09d4f8e8581d3892`, source inspection showed the handler excluded collection panels. Only the candidate ran through the full installed workflow. This checks selection and action delivery, not rule evaluation or competitor parity.
