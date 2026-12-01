#!/bin/sh
# A prior launch can leave an older, writable Listi MIME entry above the
# packaged definition. Fill missing app metadata; never force replacements.
set -eu
script=$(readlink -f "$0")
exec /bin/mimeset --apps "${script%/boot/post-install/*}/apps/Listi"
