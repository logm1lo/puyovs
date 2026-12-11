#!/usr/bin/env bash
# Checks that Linux ELF binaries were built with the hardening from CMakeModules/Hardening.cmake.
# Usage: tools/check-hardening.sh <binary>...   (exit status 1 if any check fails)
# Needs readelf (binutils). No other tools.

set -u
export LC_ALL=C

fail=0
check() { # name, condition result (0 = pass)
	if [ "$2" -eq 0 ]; then
		printf '  ok    %s\n' "$1"
	else
		printf '  FAIL  %s\n' "$1"
		fail=1
	fi
}
warn() { printf '  warn  %s\n' "$1"; }

if [ "$#" -eq 0 ]; then
	echo "usage: $0 <elf-binary>..." >&2
	exit 2
fi

for bin in "$@"; do
	echo "$bin"
	if ! readelf -h "$bin" >/dev/null 2>&1; then
		check "is an ELF file" 1
		continue
	fi
	header=$(readelf -hW "$bin")
	segments=$(readelf -lW "$bin" 2>/dev/null)
	dynamic=$(readelf -dW "$bin" 2>/dev/null)
	symbols=$(readelf -sW --dyn-syms "$bin" 2>/dev/null)
	notes=$(readelf -nW "$bin" 2>/dev/null)

	grep -q 'Type:[[:space:]]*DYN' <<<"$header"
	check "PIE (ELF type DYN)" $?

	grep -q 'GNU_RELRO' <<<"$segments"
	check "RELRO segment" $?

	grep -Eq 'BIND_NOW|FLAGS_1.*NOW' <<<"$dynamic"
	check "full RELRO (BIND_NOW)" $?

	stack=$(grep 'GNU_STACK' <<<"$segments")
	[ -n "$stack" ] && ! grep -q 'RWE' <<<"$stack"
	check "non-executable stack" $?

	grep -q '__stack_chk_fail' <<<"$symbols"
	check "stack protector" $?

	grep -Eq '__[a-z0-9_]+_chk(@|[[:space:]]|$)' <<<"$symbols"
	check "FORTIFY_SOURCE (_chk functions)" $?

	# RPATH/RUNPATH must not point at the build tree, relative paths or the current directory.
	rpaths=$(grep -E 'R(UN)?PATH' <<<"$dynamic" | sed -E 's/.*\[(.*)\].*/\1/')
	bad=0
	if [ -n "$rpaths" ]; then
		IFS=':' read -ra parts <<<"$rpaths"
		for p in "${parts[@]}"; do
			case "$p" in
			'' | . | ./* | ../* | *"/.build"* | /tmp/* | /home/*) bad=1 ;;
			'$ORIGIN'*) ;;
			/*) ;;
			*) bad=1 ;;
			esac
		done
	fi
	check "no unsafe RPATH/RUNPATH (${rpaths:-none})" $bad

	if grep -q 'Machine:.*X86-64' <<<"$header"; then
		if grep -q 'IBT' <<<"$notes" && grep -q 'SHSTK' <<<"$notes"; then
			check "CET (IBT + SHSTK property)" 0
		else
			# Any object built without -fcf-protection (e.g. a third-party static lib) drops the
			# property for the whole binary, so this is a warning, not a failure.
			warn "CET property missing (some linked object was built without -fcf-protection)"
		fi
	fi
done

exit $fail
