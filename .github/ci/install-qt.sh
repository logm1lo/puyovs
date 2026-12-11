#!/usr/bin/env bash
# Installs Qt's official Linux binaries with aqtinstall, for the AppImage. The Linux twin of
# install-qt.ps1; see there for why aqtinstall runs from a pinned commit.
#
# The AppImage ships Qt itself, and Ubuntu 24.04's Qt 6.4 is both old and, going by its
# source, unable to pick OpenSSL 3 by soname (it looks for SHLIB_VERSION_NUMBER, which
# OpenSSL 3 dropped, then takes libssl.so or the highest libssl.so.* it finds: OpenSSL 4 on
# Arch, next to the libcrypto.so.3 the room code links). Qt 6.12 loads libssl.so.3.
#
# Usage: install-qt.sh <version> <arch> <work dir> <archive>...
# Prints the Qt prefix on the last line, and writes QT_ROOT to GITHUB_ENV when that is set.

set -euo pipefail

aqt_commit=4c759852b1108cc801d8e24979136b895b5155d4 # master, 2026-11-22
aqt_sha256=79c626ced685185092d5a8a34976328b79c7e9e1b30aa83bbf6c4a0ddad61162

version=$1 arch=$2 work=$(realpath -m "$3")
shift 3
here=$(cd "$(dirname "$0")" && pwd)

mkdir -p "$work/src"
archive="$work/aqtinstall.tar.gz"
curl -sSfL -o "$archive" "https://github.com/miurahr/aqtinstall/archive/$aqt_commit.tar.gz"
echo "$aqt_sha256  $archive" | sha256sum -c --quiet - || { echo "SHA-256 mismatch for aqtinstall $aqt_commit" >&2; exit 1; }
echo "ok  aqtinstall $aqt_commit ($aqt_sha256)"
tar -xzf "$archive" -C "$work/src"
aqt_root="$work/src/aqtinstall-$aqt_commit"
echo '__version__ = "3.3.1.dev0"' >"$aqt_root/aqt/version.py"

python3 -m venv "$work/venv"
"$work/venv/bin/python" -m pip install --disable-pip-version-check --require-hashes \
	--only-binary=:all: -r "$here/aqt-requirements-linux.txt"

archives=()
[ $# -gt 0 ] && archives=(--archives "$@")
# From the work folder: aqtinstall writes aqtinstall.log into the current directory.
(cd "$work" && PYTHONPATH="$aqt_root" "$work/venv/bin/python" -m aqt install-qt linux desktop \
	"$version" "$arch" --outputdir "$work/Qt" "${archives[@]}")

prefix=$(find "$work/Qt/$version" -mindepth 1 -maxdepth 1 -type d | head -n 1)
[ -x "$prefix/bin/qmake" ] || { echo "Qt $version was not installed" >&2; exit 1; }
[ -n "${GITHUB_ENV:-}" ] && echo "QT_ROOT=$prefix" >>"$GITHUB_ENV"
echo "$prefix"
