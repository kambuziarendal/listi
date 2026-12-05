# PowerPoint slide text in Inspector — 2026-12-05

Installed Haiku build `c13f45d93c9bbb01` passed the slide-text test. Selecting a presentation showed a read-only excerpt from its first slide. Previous and Next followed the presentation order (parts 3, 1, 2), stopped at either end, and showed text matching an independent extraction. Switching presentations reset the selection to the first slide. An invalid file cleared the old text and navigation controls.

The previously tested DOCX and XLSX excerpts still worked. All five source files and their BFS attributes were unchanged. This verifies text access, not slide layout, images, animations or notes.
