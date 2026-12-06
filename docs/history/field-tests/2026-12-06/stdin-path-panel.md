# Pipe paths into a panel — Linux host check

Base c334fa61, incremental patch d3d5acbd8bc7 after paste-as-panel. A real stdin pipe carried relative paths through the sender and receiver branch to the resolver. One filename with a space resolved against the sender's directory; one missing path remained unresolved. The last line needed no trailing newline. Empty input, NUL and input over 32 KiB were rejected before dispatch.

The host used message and roster adapters, not the native window queue. Successful dispatch is not proof of a visible panel. Cold and running Listi on Haiku remain untested.
