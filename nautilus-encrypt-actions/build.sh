#!/usr/bin/env bash
# Descarrega o Nautilus 48.3, aplica o patch do Encrypt, compila e instala.
set -euo pipefail

VERSION="48.3"
PREFIX="${PREFIX:-/usr/local}"
WORK="${WORK:-$PWD/work}"
PATCH="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/encrypt-anymous.patch"

mkdir -p "$WORK"
cd "$WORK"

TARBALL="nautilus_${VERSION}.orig.tar.xz"
if [[ ! -f "$TARBALL" ]]; then
    curl -fL --retry 3 -O "https://deb.debian.org/debian/pool/main/n/nautilus/$TARBALL"
fi

rm -rf "nautilus-$VERSION"
tar xf "$TARBALL"
cd "nautilus-$VERSION"

patch -p1 < "$PATCH"

meson setup build --prefix="$PREFIX" \
    -Ddocs=false -Dtests=none -Dintrospection=false -Dselinux=false
ninja -C build

sudo ninja -C build install
sudo glib-compile-schemas "$PREFIX/share/glib-2.0/schemas"
sudo update-desktop-database -q "$PREFIX/share/applications" || true
sudo gtk4-update-icon-cache -q -t -f "$PREFIX/share/icons/hicolor" || true

echo "Encrypt instalado em $PREFIX"
