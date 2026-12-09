#!/bin/sh
# Run at the source root; preserve repository-relative links in the HPKG.
set -eu
destination=${1:?documentation destination required}
mkdir -p "$destination/reference/libvterm" "$destination/src/vendor"
cp LICENSE README.md CHANGELOG.md CONTRIBUTING.md TRANSLATING.md "$destination/"
cp -R docs "$destination/"
cp -R src/vendor/p7zip "$destination/reference/"
cp src/vendor/libvterm/LICENSE src/vendor/libvterm/README.listi "$destination/reference/libvterm/"
# Keep the original installed notice locations as well as their source-tree paths.
ln -s ../../reference/p7zip "$destination/src/vendor/p7zip"
ln -s ../../reference/libvterm "$destination/src/vendor/libvterm"
for fixture in sevenzip multipart; do
    notice_dir="tests/fixtures/$fixture"
    mkdir -p "$destination/$notice_dir"
    cp "$notice_dir/LICENSE-libarchive.txt" "$destination/$notice_dir/"
done
