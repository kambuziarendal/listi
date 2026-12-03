#!/bin/sh
# A prior launch can leave an older, writable Listi MIME entry above the
# packaged definition. Fill missing app metadata; never force replacements.
set -eu
script=$(readlink -f "$0")
root=${script%/boot/post-install/*}
/bin/mimeset --apps "$root/apps/Listi"
exec "$root/lib/listi/RefreshFolderRegistration"
