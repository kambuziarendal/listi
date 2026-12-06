# Confirmed folder membership and baseline review

Installed Haiku, 1,024 files: in six ordinary copies (two per implementation), median time from Copy to the first confirmed exact destination listing was 51.501 s on reference 1064ba44, 50.007 s on private candidate 9d5b1420 and 8.513 s in Tracker. Listi waited for job completion and panel readiness; Tracker waited for the row count and read PoseView. Bytes were verified afterwards. These are upper bounds on confirmed membership, not first paint or copy-engine timings. Do not integrate the candidate: the separate passive-window byte trials regressed in both pairs.

Linux host only, private patch 6fc68cafe4f8 against c334fa61: a one-sided content-change filter identified the left-only and right-only updates among seven synthetic baseline pairs; limiting display to one retained a total of two. The existing conflict filter still returned its original row. No real baseline load, file hashing, copy or Haiku dialog was tested.
