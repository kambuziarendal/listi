# Find a command from the folder background

On baseline c334fa61, the private patch (SHA-256 prefix 7d3f3cf55307) adds **Find a command…** to the folder background menu without requiring a selected file.

A Linux harness ran the menu builder with recording stand-ins. Both cases went from zero palette entries to one enabled entry with command ID 1668116577; other entries retained their order and state. Opening the palette from an inactive pane, acting on the correct pane, and dismissing with Esc remain untested on Haiku. No product change was published.
