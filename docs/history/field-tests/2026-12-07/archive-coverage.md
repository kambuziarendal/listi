# Checking originals against an archive

On private candidate f99da679d1581c7f installed in a Haiku VM, Listi matched a renamed RAW file by content. It rejected a same-size XMP file with different bytes and ignored an exact copy outside the selected archive. The complete scan reported one match and two nonmatches.

With a copy below the scan depth limit, Listi retained the confirmed match and reported the other two originals as unknown rather than absent. An independent check found the contents, names, inodes, modes and modification times of all six pre-existing files unchanged. Permission denial was tested only on the host. This is not a release or a backup verification.
