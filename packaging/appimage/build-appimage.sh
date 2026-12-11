#!/usr/bin/env bash
# Builds PuyoVS-<version>-x86_64.AppImage from this source tree.
#
# Meant for the ubuntu:24.04 container the release workflow uses (glibc 2.39), with the packages
# in ubuntu-packages.txt: the AppImage then runs on that and anything newer (Debian 13, current
# Fedora and Arch). Qt is the official 6.12 build (.github/ci/install-qt.sh), not Ubuntu's 6.4.
#
# The tools come from fixed releases, each checked against its SHA-256. libssl and libcrypto
# are left out: the AppImage uses the system's OpenSSL 3, which the distribution patches
# (on Arch that is the openssl-3 package).
#
# Usage: packaging/appimage/build-appimage.sh <work dir> <output dir>

set -euo pipefail

work=$(realpath -m "$1")
out=$(realpath -m "$2")
src=$(cd "$(dirname "$0")/../.." && pwd)
appid=io.github.logm1lo.PuyoVS

tool() { # name url sha256
	local path="$work/tools/$1"
	if [ ! -f "$path" ] || ! echo "$3  $path" | sha256sum -c --quiet - 2>/dev/null; then
		curl -sSfL -o "$path" "$2"
		echo "$3  $path" | sha256sum -c --quiet - || { echo "SHA-256 mismatch for $2" >&2; exit 1; }
	fi
	chmod +x "$path"
	echo "ok  $1 ($3)"
}

mkdir -p "$work/tools" "$out"
tool linuxdeploy-x86_64.AppImage \
	https://github.com/linuxdeploy/linuxdeploy/releases/download/1-alpha-20251107-1/linuxdeploy-x86_64.AppImage \
	c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
tool linuxdeploy-plugin-qt-x86_64.AppImage \
	https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/1-alpha-20250213-1/linuxdeploy-plugin-qt-x86_64.AppImage \
	15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724
tool appimagetool-x86_64.AppImage \
	https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage \
	ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
# The runtime the AppImage starts with. Given explicitly, so appimagetool doesn't fetch the
# latest one at build time.
tool runtime-x86_64 \
	https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64 \
	2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d

# No FUSE in containers.
export APPIMAGE_EXTRACT_AND_RUN=1
export PATH="$work/tools:$PATH"

qt=$("$src/.github/ci/install-qt.sh" 6.12.1 linux_gcc_64 "$work/qt" qtbase qtwayland qtsvg icu | tail -n 1)
export LD_LIBRARY_PATH="$qt/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

build="$work/build"
appdir="$work/AppDir"
rm -rf "$appdir"
# The release preset (bundled, patched libvorbis), installed under /usr inside the AppDir.
cmake -S "$src" -B "$build" --preset linux-release -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_PREFIX_PATH="$qt"
cmake --build "$build"
DESTDIR="$appdir" cmake --install "$build"
version=$(sed -n 's/^project(puyovs VERSION \([0-9.]*\)).*/\1/p' "$src/CMakeLists.txt")

export QMAKE="$qt/bin/qmake"
# Native Wayland as well as X11 (xcb is deployed by default).
export EXTRA_PLATFORM_PLUGINS="libqwayland.so"
# The Wayland client's shell, decoration and buffer plugins; the Qt plugin deploys them under
# this module name.
export EXTRA_QT_MODULES="waylandcompositor"
linuxdeploy-x86_64.AppImage --appdir "$appdir" --plugin qt \
	--executable "$appdir/usr/bin/puyovs-server" \
	--desktop-file "$appdir/usr/share/applications/$appid.desktop" \
	--icon-file "$appdir/usr/share/icons/hicolor/256x256/apps/$appid.png" \
	--exclude-library 'libssl.so*' --exclude-library 'libcrypto.so*'

# linuxdeploy honours --exclude-library, but the Qt plugin of this release deploys the
# dependencies of Qt's own libraries without it (Ubuntu's QtNetwork pulls libcrypto in through
# libproxy and libssh), and its exclusion flag only exists in unpinnable continuous builds. So
# OpenSSL is removed here; the libraries that use it find the system's libcrypto.so.3.
find "$appdir" \( -name 'libssl.so*' -o -name 'libcrypto.so*' \) -print -delete
rm -rf "$appdir/usr/share/doc/libssl3t64"

# Qt's TLS backend is what rooms use; without it the game can't join one.
test -f "$appdir/usr/plugins/tls/libqopensslbackend.so" || { echo "Qt OpenSSL TLS plugin missing" >&2; exit 1; }
# No pipe into grep -q: with pipefail, find killed by SIGPIPE after the first match would make the
# test fail exactly when OpenSSL is there.
if [ -n "$(find "$appdir" \( -name 'libssl.so*' -o -name 'libcrypto.so*' \) -print -quit)" ]; then
	echo "OpenSSL was bundled; it must come from the system" >&2
	exit 1
fi
"$src/tools/check-hardening.sh" "$appdir/usr/bin/PuyoVS" "$appdir/usr/bin/puyovs-server"

# The game only uses the data next to its binary when no one but the owner can write the folders
# on the way (Client/paths.h, installedAssetsDir); a umask of 002 would make it fall back.
chmod -R go-w "$appdir"

# What the AppImage bundles besides the game, for the SBOM (tools/gen-sbom.py --components).
"$src/packaging/appimage/list-components.sh" "$appdir" "$qt" "$out/components-appimage.json"

file="$out/PuyoVS-$version-x86_64.AppImage"
ARCH=x86_64 appimagetool-x86_64.AppImage --runtime-file "$work/tools/runtime-x86_64" "$appdir" "$file"
echo "built $file"
