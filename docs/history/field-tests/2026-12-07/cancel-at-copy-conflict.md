# Cancelling a multi-file copy at a name conflict

Private installed Haiku revision 28bca649905d1592 and Tracker, same guest. Both had delivered Alpha when Bravo collided. Listi's Abort stopped the remaining job; Tracker's Cancel kept the existing Bravo and continued with Charlie.

After the owner moved the conflicting file aside, Listi offered only Charlie for resume. Bravo required a fresh selection. Tracker needed only Bravo copied again. Independent reads matched all 11 expected paths and byte contents, including the preserved owner files. This tests the conflict dialog, not cancellation during a file write or a public release.
