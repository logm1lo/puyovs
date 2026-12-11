#!/usr/bin/env bash
# Writes the AUR copy of the PKGBUILD for a release tag: the repository's PKGBUILD with pkgver set
# to the tag and the checksums filled in (pacman 6.1 and newer checksum git sources), plus
# .SRCINFO. Run it on Arch after the tag is pushed; then commit and push <out dir> to
# ssh://aur@aur.archlinux.org/puyovs.git.
#
# The repository copy keeps SKIP because it can't hold a checksum of the tag it is part of. With
# the checksum the AUR package only builds from the tag as it was when this ran; tags v* can only
# be created, moved or deleted by repository admins (tag ruleset).
#
# Usage: packaging/arch/make-aur.sh <version, e.g. 32.1.0> <out dir>

set -euo pipefail

version=$1
out=$2
src=$(cd "$(dirname "$0")/../.." && pwd)

[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "version must look like 32.1.0" >&2; exit 1; }
command -v makepkg >/dev/null || { echo "makepkg not found; run this on Arch" >&2; exit 1; }

mkdir -p "$out"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

# The PKGBUILD as it is in the tag, not in the working tree, so the AUR copy matches the release.
git -C "$src" rev-parse -q --verify "refs/tags/v$version" >/dev/null ||
	{ echo "no tag v$version in $src; fetch the tags first" >&2; exit 1; }
git -C "$src" show "v$version:PKGBUILD" >"$work/PKGBUILD.tag"
# The note's last line must be there, or sed's range would run to the end of the file.
grep -q '^# 6\.1 checksums git sources), so a tag moved later no longer matches\.$' "$work/PKGBUILD.tag" ||
	{ echo "the PKGBUILD's SKIP note has changed; update make-aur.sh" >&2; exit 1; }

# pkgver from the argument, pkgrel 1, and the header note about SKIP replaced.
sed -e "s/^pkgver=.*/pkgver=$version/" -e 's/^pkgrel=.*/pkgrel=1/' \
	-e '/^# This copy can.t hold a checksum/,/^# 6\.1 checksums git sources), so a tag moved later no longer matches\.$/c\
# Checksums pin the tag and the ENet commit (made with packaging/arch/make-aur.sh in the\
# repository).' \
	"$work/PKGBUILD.tag" >"$work/PKGBUILD"
rm "$work/PKGBUILD.tag"
grep -q '^# Checksums pin the tag' "$work/PKGBUILD" || { echo "could not replace the PKGBUILD header note" >&2; exit 1; }

# makepkg -g downloads the sources (the tag from GitHub, ENet at its commit) and prints the sums.
(
	cd "$work"
	# makepkg's progress and errors go to stderr and stay visible; only the sums are captured.
	sums=$(makepkg -g)
	grep -q "^sha256sums=('[0-9a-f]\{64\}'" <<<"$sums" || { echo "makepkg -g gave no checksums:" >&2; echo "$sums" >&2; exit 1; }
	if grep -q "'SKIP'" <<<"$sums"; then
		echo "a source still has SKIP; pacman 6.1 or newer is needed for git checksums" >&2
		exit 1
	fi
	# Replace the sha256sums array (two lines in the repository copy) with the computed one.
	awk -v sums="$sums" '
		/^sha256sums=\(/ { print sums; skip = !/\)$/; next }
		skip { if (/\)$/) skip = 0; next }
		{ print }
	' PKGBUILD >PKGBUILD.new
	mv PKGBUILD.new PKGBUILD
	makepkg --printsrcinfo >.SRCINFO
)

cp "$work/PKGBUILD" "$work/.SRCINFO" "$out/"
echo "wrote $out/PKGBUILD and $out/.SRCINFO for v$version:"
grep -A2 '^sha256sums' "$out/PKGBUILD"
