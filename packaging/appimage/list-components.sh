#!/usr/bin/env bash
# Lists the libraries an AppDir bundles, for tools/gen-sbom.py --components: Qt (and the ICU that
# comes with it) from the official Qt build, everything else by the Ubuntu package that owns it.
# Fails on a library it can't account for, so the SBOM never silently misses one.
#
# Usage: packaging/appimage/list-components.sh <AppDir> <Qt prefix> <output.json>

set -euo pipefail

appdir=$1
qt=$2
out=$3

qt_version=$("$qt/bin/qmake" -query QT_VERSION)
safe='^[A-Za-z0-9._+~:@/?=-]{1,200}$'

declare -A debs=()
qt_used=0
icu=""
while IFS= read -r -d '' lib; do
	name=$(basename "$lib")
	if [ -e "$qt/lib/$name" ]; then
		case "$name" in
		libicu*) icu=$(sed -n 's/^libicu[a-z]*\.so\.\([0-9][0-9.]*\).*/\1/p' <<<"$name") ;;
		*) qt_used=1 ;;
		esac
		continue
	fi
	owner=$(dpkg -S "*/$name" 2>/dev/null | head -n 1 | cut -d: -f1) || true
	if [ -z "$owner" ]; then
		echo "list-components: no package owns $name" >&2
		exit 1
	fi
	debs[$owner]=1
done < <(find "$appdir/usr/lib" -maxdepth 1 -type f -name '*.so*' -print0)

[ "$qt_used" = 1 ] || { echo "list-components: no Qt library in $appdir" >&2; exit 1; }

entry() { # name version license purl url
	for v in "$1" "$2" "$4"; do
		[[ $v =~ $safe || $v == "Qt" || $v == "ICU" ]] || { echo "list-components: unsafe value '$v'" >&2; exit 1; }
	done
	printf '  {"name": "%s", "version": "%s", "package": "appimage", %s"purl": "%s", "url": "%s"}' \
		"$1" "$2" "${3:+\"license\": \"$3\", }" "$4" "$5"
}

# Written to a temporary file first, so a failure never leaves a half-written list behind.
tmp="$out.tmp"
trap 'rm -f "$tmp"' EXIT
{
	echo "["
	entry Qt "$qt_version" LGPL-3.0-only "pkg:generic/qt@$qt_version" https://www.qt.io/
	if [ -n "$icu" ]; then
		echo ","
		entry ICU "$icu" Unicode-3.0 "pkg:generic/icu@$icu" https://icu.unicode.org/
	fi
	for pkg in $(printf '%s\n' "${!debs[@]}" | sort); do
		ver=$(dpkg-query -W -f '${Version}' "$pkg")
		echo ","
		entry "$pkg" "$ver" "" "pkg:deb/ubuntu/$pkg@$ver?distro=ubuntu-24.04" "https://packages.ubuntu.com/noble/$pkg"
	done
	echo
	echo "]"
} >"$tmp"
mv "$tmp" "$out"
trap - EXIT
echo "wrote $out (Qt $qt_version${icu:+, ICU $icu}, ${#debs[@]} Ubuntu packages)"
