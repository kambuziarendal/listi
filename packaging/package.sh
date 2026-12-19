#!/bin/sh
set -eu
[ "$(uname -s)" = Haiku ] || { echo 'Build and package inside Haiku.' >&2; exit 1; }
version=${1:?version required}
metadata_version=$(awk '$1 == "version" { print $2 }' PackageInfo)
revision=${metadata_version##*-}
case "$revision" in ''|0*|*[!0-9]*) echo 'Invalid package revision.' >&2; exit 1 ;; esac
[ "$metadata_version" = "$version-$revision" ] || { echo 'Package version mismatch.' >&2; exit 1; }
set -- src/objects.*-release/Listi
[ "$#" = 1 ] && [ -x "$1" ] || { echo 'Expected one linked release binary.' >&2; exit 1; }
mkdir -p build dist
stage=$(mktemp -d build/package.XXXXXX)
if [ -z "${LISTI_SET_MARKER:-}" ]; then
    trap 'rm -rf "$stage"' EXIT HUP INT TERM
fi
# A private set starts in a fresh source export. Retain its stage for review.
mark_package() {
    [ -n "${LISTI_SET_MARKER:-}" ] || return 0
    mkdir -p "$1/data/listi/builds"
    cp "$LISTI_SET_MARKER" "$1/data/listi/builds/$2.json"
}
mkdir -p "$stage/apps" "$stage/data/licenses" "$stage/data/deskbar/menu/Applications" "$stage/documentation/packages/listi"
cp "$1" "$stage/apps/Listi"
# Include Listi in FileTypes even before its first launch. Use Haiku's
# system definitions for lookup, but write only to the staged MIME database.
(
    cd "$stage"
    mkdir -p data/mime_db
    mimeset -f --all --mimedb data/mime_db \
        --mimedb "$(finddir B_SYSTEM_DATA_DIRECTORY)/mime_db" apps/Listi
    entry=data/mime_db/application/x-vnd.listi
    catattr -r META:FILE_TYPES "$entry" > /dev/null
    # The generated app hint points into this temporary staging directory.
    rmattr META:PPATH "$entry"
    if [ -e data/mime_db/application/x-vnd.be-directory ]; then
        echo 'Refusing to package a replacement for the system Folder type.' >&2
        exit 1
    fi
)
mkdir -p "$stage/add-ons/Tracker"
"${CXX:-g++}" -std=c++17 -shared -fPIC packaging/OpenFolderInListi.cpp \
    -o "$stage/add-ons/Tracker/Open current folder in Listi" -lbe
mkdir -p "$stage/bin"
"${CXX:-g++}" -std=c++17 -Wno-multichar packaging/ListiPaths.cpp -o "$stage/bin/listi-paths" -lbe
mkdir -p "$stage/lib/listi"
private_headers="$(finddir B_SYSTEM_DEVELOP_DIRECTORY)/headers/private"
"${CXX:-g++}" -std=c++17 -Wall -Wextra -Wno-multichar \
    -isystem "$private_headers/app" \
    packaging/RefreshFolderRegistration.cpp -o "$stage/lib/listi/RefreshFolderRegistration" -lbe
cp tools/listi-music-lookup.py tools/listi-album-edition.py tools/listi-recording-match.py tools/listi_audio_format.py "$stage/lib/listi/"
mkdir -p "$stage/boot/post-install"
cp packaging/register-listi-types.sh "$stage/boot/post-install/"
cp PackageInfo "$stage/.PackageInfo"
mark_package "$stage" listi
cp LICENSE "$stage/data/licenses/MIT"
cp src/vendor/p7zip/copying.txt "$stage/data/licenses/LGPL-2.1"
sh packaging/stage-docs.sh "$stage/documentation/packages/listi"
ln -s /boot/system/apps/Listi "$stage/data/deskbar/menu/Applications/Listi"
# Normalize mtimes. Haiku package also records filesystem atime/creation time,
# so package-container bytes are not guaranteed identical across rebuilds.
export SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-$(git log -1 --format=%ct 2>/dev/null || echo 1794600000)}
python3 - "$stage" <<'PY'
import os,sys
root=sys.argv[1];stamp=int(os.environ['SOURCE_DATE_EPOCH'])
for base,dirs,files in os.walk(root,topdown=False):
 for name in files+dirs:os.utime(os.path.join(base,name),(stamp,stamp),follow_symlinks=False)
os.utime(root,(stamp,stamp))
PY
package create -C "$stage" "dist/Listi-$metadata_version-x86_64.hpkg"

# Optional add-ons are separate packages with the same version as the core.
grep -qx " listi_build = $metadata_version" PackageInfo ||
    { echo 'Core build requirement mismatch.' >&2; exit 1; }
for name in archive_extra inspect media net tools; do
    info=plugins/$name/PackageInfo
    plugin_version=$(awk '$1 == "version" { print $2 }' "$info")
    [ "$plugin_version" = "$metadata_version" ] || { echo "Plugin version mismatch: $name" >&2; exit 1; }
    grep -qx " listi_build == $metadata_version" "$info" ||
        { echo "Plugin build requirement mismatch: $name" >&2; exit 1; }
    extra="$stage/$name"
    mkdir -p "$extra/add-ons/Listi" "$extra/data/licenses"
    make -C "plugins/$name" -B OUT="$PWD/$extra/add-ons/Listi"
    cp "$info" "$extra/.PackageInfo"
    mark_package "$extra" "listi_$name"
    cp LICENSE "$extra/data/licenses/MIT"
    if [ "$name" = tools ]; then
        cp src/vendor/libvterm/LICENSE "$extra/data/licenses/libvterm"
        make -C src listi-history-helper
        mkdir -p "$extra/lib/listi"
        cp "${1%/*}/ListiHistory" "$extra/lib/listi/ListiHistory"
    fi
    package create -C "$extra" "dist/listi_$name-$metadata_version-x86_64.hpkg"
done
