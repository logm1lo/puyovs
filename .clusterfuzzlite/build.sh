#!/bin/bash -eu
# Builds the fuzz targets with the sanitizer and engine flags ClusterFuzzLite sets, and packs
# each target's seed corpus from fuzz/corpus.

# Qt and OpenSSL come from Ubuntu, built against libstdc++, so the targets use it too. OSS-Fuzz
# adds -stdlib=libc++, which only MemorySanitizer needs; this project runs ASan and UBSan.
export CXXFLAGS="${CXXFLAGS//-stdlib=libc++/}"

cmake -S "$SRC/puyovs" -B "$WORK/build" -G Ninja \
	-DCMAKE_BUILD_TYPE=RelWithDebInfo \
	-DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
	-DPVS_FUZZ=ON \
	-DPVS_FUZZ_ENGINE="$LIB_FUZZING_ENGINE" \
	-DPVS_BUILD_TESTS=OFF \
	-DPVS_HARDENING=OFF \
	-DPVS_USE_KEYCHAIN=OFF

targets="fuzz_message fuzz_packet fuzz_room_server fuzz_frame fuzz_animation_xml fuzz_replay fuzz_vorbis fuzz_release_json fuzz_update_manifest"
# shellcheck disable=SC2086
cmake --build "$WORK/build" --target $targets

# The fuzzers run in OSS-Fuzz's base-runner image (Ubuntu 24.04 like the builder), which has no
# Qt or OpenSSL. Every shared library a target loads, except glibc's own, goes into $OUT/lib, and
# the targets look there first (DT_RPATH, so it also applies to the libraries' own dependencies).
mkdir -p "$OUT/lib"
for t in $targets; do
	cp "$WORK/build/fuzz/$t" "$OUT/"
	ldd "$OUT/$t" | awk '$3 ~ /^\// { print $3 }' | while read -r lib; do
		case "$(basename "$lib")" in
		libc.so.* | libm.so.* | libdl.so.* | libpthread.so.* | librt.so.* | ld-linux*) ;;
		*) cp -L -n "$lib" "$OUT/lib/" ;;
		esac
	done
	# shellcheck disable=SC2016 # $ORIGIN is for the loader, not the shell
	patchelf --force-rpath --set-rpath '$ORIGIN/lib' "$OUT/$t"
done
# Some copied libraries carry their own RUNPATH (libproxy points at its backend folder), which
# wins over the target's; point those at their new neighbours.
for lib in "$OUT"/lib/*; do
	if [ -n "$(patchelf --print-rpath "$lib")" ]; then
		# shellcheck disable=SC2016
		patchelf --set-rpath '$ORIGIN' "$lib"
	fi
done

seed() { # target corpus-folder
	(cd "$SRC/puyovs/fuzz/corpus/$2" && zip -q -r "$OUT/$1_seed_corpus.zip" .)
}
seed fuzz_message message
seed fuzz_packet packet
seed fuzz_animation_xml animation
seed fuzz_replay replay
seed fuzz_vorbis vorbis
seed fuzz_release_json release
seed fuzz_update_manifest update
