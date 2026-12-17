#!/bin/bash
# Runs only on the disposable upstream Haiku guest, before candidate export.
# Base system/compiler packages come from the pinned image. Direct additions
# are versioned and content-pinned. pkgman resolves their runtime dependencies.
set -euo pipefail
test "$(uname -s)" = Haiku
test "$(uname -m)" = x86_64
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"

cat > packages.sha256 <<'PINS'
0692823b73a2cf7a41cb8e68d3b082559402739276284c567642017a0440c136 arj-3.10.22-2-x86_64.hpkg
07edd51ecdb7bdc4235649fba82c75c9b1965c960ec9964b2ef2a2f074667e13 curl_devel-8.24.0-1-x86_64.hpkg
241dc079dce5b8d41843b88a96f50980cb7517c4081f7585b5a4dca58ab47f8c jbig2dec-0.19-3-x86_64.hpkg
f4794d267036b97cafb5011614934a708a8ad7d934b00236542777e7420e984b lha-1.14i.ac20211125-1-x86_64.hpkg
ccd35cc312d27ebf4312561a98579c3fb927010604cc78376b490c794bdd3e9a libarchive_devel-3.7.9-2-x86_64.hpkg
1afc573c2682bdad5e678609158dfb1a83605b70f8979468671897bd528753dd libssh2_devel-1.11.1-1-x86_64.hpkg
20e5a5da5baeca1193d9d985576b2f35596af794952b761643deca0266c654c1 mupdf-1.20.3-3-x86_64.hpkg
e781ec6d2a4343cb42580b28f669675159967610a449f96efcd5eae6b50e9763 mupdf_tools-1.20.3-3-x86_64.hpkg
f12c31901e68c923bd6ae51f76e0b4516d2ccfb880d765454dea199f873e2ff7 p7zip-17.05-2-x86_64.hpkg
2b2648e67b5cc7d6f154aedef103c472f7955311761a8bc927168bbe723f0ac3 poppler25.12_tools-25.12.0-2-x86_64.hpkg
9f1abe57e4ea0651f0daff18928e23ce9e8d52aff044a36c4ba585904452c2ca samba4_devel-4.22.0-1-x86_64.hpkg
15f1031806de5bdc5ef2bfe19d0dc4689dee275b247c9838e5d255aac0832a34 sqlite-3.54.1.0-1-x86_64.hpkg
16d6ccc9407fd88ab45203df022fdc2e0ff8d56413b77902c21fad83294cce93 sqlite_devel-3.54.1.0-1-x86_64.hpkg
813a8bd1f934bee607936f0028d67f14c8c939da6447a351430c67ea66df7901 zlib_devel-1.3.2-1-x86_64.hpkg
PINS
repository=https://eu.hpkg.haiku-os.org/haikuports/r1beta6/x86_64/current/packages
packages=()
while read -r hash name; do
  if [[ -f /boot/system/packages/$name ]]; then
    # Validate the base's copy too. Do not ask pkgman to reinstall it.
    ln -s "/boot/system/packages/$name" "$name"
  else
    echo "Fetching $name"
    curl -fsSL --retry 2 --max-time 180 --proto '=https' --proto-redir '=https' \
      -o "$name" "$repository/$name"
    packages+=("$work/$name")
  fi
done < packages.sha256
sha256sum -c packages.sha256

# samba4 -> cryptography_python310 still requires pyasn1_python310.
# HaikuPorts c44e74c3 now packages this pure Python wheel only for 3.14.
# Use its exact wheel and checksum, but stage it for the required interpreter.
wheel=pyasn1-0.6.5-py3-none-any.whl
curl -fsSL --retry 2 --max-time 180 --proto '=https' --proto-redir '=https' \
  -o "$wheel" "https://files.pythonhosted.org/packages/py3/p/pyasn1/$wheel"
echo "4017b0fce125096b8573b39c989fdb1a4b19cf761e683398184550fea0e66587  $wheel" | sha256sum -c -
site=stage/lib/python3.10/vendor-packages
mkdir -p "$site" stage/data/licenses
python3 -m zipfile -e "$wheel" "$site"
cp "$site/pyasn1-0.6.5.dist-info/licenses/LICENSE.rst" 'stage/data/licenses/BSD (2-clause)'
cat > stage/.PackageInfo <<'INFO'
name pyasn1_python310
version 0.6.5-1
architecture any
summary "Pure Python ASN.1 types and codecs"
description "Python 3.10 dependency for Samba in the disposable CI guest"
packager "Listi CI"
vendor "Listi CI"
copyrights { "2005-2020 Ilya Etingof" }
licenses { "BSD (2-clause)" }
provides { pyasn1_python310 = 0.6.5 }
requires {
 haiku
 cmd:python3.10
}
INFO
provider=pyasn1_python310-0.6.5-1-any.hpkg
if [[ ! -f /boot/system/packages/$provider ]]; then
  package create -C stage "$provider"
  sha256sum "$provider" > provider.sha256
  packages+=("$work/$provider")
fi

if (( ${#packages[@]} )); then
  pkgman refresh
  pkgman install -y "${packages[@]}"
fi
# Ensure the solver did not silently substitute an unpinned direct addition.
(cd /boot/system/packages && sha256sum -c "$work/packages.sha256")
if [[ -f provider.sha256 ]]; then
  (cd /boot/system/packages && sha256sum -c "$work/provider.sha256")
fi
# Package timestamps vary; also check the installed payload on a repeated run.
(cd stage && find lib -type f -exec sha256sum {} +) > wheel.sha256
(cd /boot/system && sha256sum -c "$work/wheel.sha256")
python3.10 -I -c 'import pyasn1, sys; sys.exit(pyasn1.__version__ != "0.6.5")'
for command in g++ make python3 arj lha mutool pdftoppm; do
  command -v "$command"
done
