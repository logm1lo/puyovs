#!/usr/bin/env bash
# Builds the PKGBUILD in an archlinux container from a local commit instead of the release tag,
# so CI can try it before a tag exists. Runs as root: installs the dependencies, then makepkg as
# an unprivileged user (makepkg refuses root), then namcap on the result.
#
# Usage: packaging/arch/ci-makepkg.sh <git repo> <commit> <output dir>

set -euo pipefail
repo=$(realpath "$1") commit=$2 out=$(realpath -m "$3")
here=$(cd "$(dirname "$0")" && pwd)

# shellcheck source=/dev/null
source "$here/../../PKGBUILD"
# shellcheck disable=SC2154 # depends and makedepends come from the PKGBUILD
pacman -Syu --noconfirm --needed base-devel namcap "${depends[@]}" "${makedepends[@]}"

id builder >/dev/null 2>&1 || useradd -m builder
work=/home/builder/pkg
rm -rf "$work" && mkdir -p "$work" "$out"
sed "s|^source=(\"puyovs::git+https://github.com/logm1lo/puyovs.git#tag=v\${pkgver}\"|source=(\"puyovs::git+file://$repo#commit=$commit\"|" \
	"$here/../../PKGBUILD" >"$work/PKGBUILD"
grep -q "git+file://$repo#commit=$commit" "$work/PKGBUILD" || { echo "source rewrite failed" >&2; exit 1; }
chown -R builder: "$work"
git config --system --add safe.directory '*'
su builder -c "cd $work && makepkg --noconfirm --cleanbuild"
namcap "$work"/PKGBUILD
namcap "$work"/*.pkg.tar.zst
cp "$work"/*.pkg.tar.zst "$out/"
