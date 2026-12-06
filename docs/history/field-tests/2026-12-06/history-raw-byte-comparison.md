# Comparing saved and current bytes — 2026-12-06

On c334fa61 with binary-context patch 71364af8f81a and private increment 299c98622be5, a Linux file-backed history adapter reported FF versus 01 at offset 1 and distinguished CRLF from LF. Identical bytes, early EOF and the 256 KiB input cap were checked. Both changed translation units passed Haiku-header syntax checks. This does not verify the native history store, GUI or package.
