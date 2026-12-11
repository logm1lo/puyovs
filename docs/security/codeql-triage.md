# CodeQL triage

First CodeQL run: workflow run 48485459633 on `b8543db` (query suite `security-extended`),
140 open alerts. Every alert has a verdict below. Alerts marked "fixed" close on the next
analysis. The others are dismissed in GitHub code scanning with the reason in the "GitHub
reason" column and a comment pointing to this file.

Alert numbers are GitHub's (`/security/code-scanning/<number>`). Lines are as of `b8543db`.

## Summary

| Verdict | Alerts | Where |
|---|---|---|
| Fixed | 13 | Audiolib (`821a0ad`), CMake probe files (`8e9d406`) |
| False positive | 7 | Audiolib, Puyolib, FreeType, libspng |
| Used in tests | 19 | Tests, Audiotest |
| Won't fix: upstream, not reachable from game input | 101 | SDL, FreeType, jsoncpp test runner, vgmstream, speex |

Nothing here is a vulnerability reachable from the network, a pack or a replay at the
repo's 80% bar. The vgmstream offset products are listed under "Needs manual check".

## Fixed

| Alerts | Rule | Location | Fix |
|---|---|---|---|
| 20, 21, 22 | cpp/integer-multiplication-cast-to-long | `Audiolib/stream.cpp:167,172,174` | Byte counts multiplied in `size_t` (`821a0ad`) |
| 23 | cpp/integer-multiplication-cast-to-long | `Audiolib/stream.cpp:271` | `Stream::toRaw` uses a vector and `size_t` sizes (`821a0ad`) |
| 9 | cpp/integer-multiplication-cast-to-long | `Audiolib/mixer.cpp:78` | `size_t` product (`821a0ad`) |
| 8 | cpp/integer-multiplication-cast-to-long | `Audiolib/readers/pcmreader.cpp:30` | `size_t` product, zero frame size refused (`821a0ad`) |
| 10 | cpp/integer-multiplication-cast-to-long | `Audiolib/readers/vgmreader.cpp:92` | Vector instead of an unchecked `malloc`, `size_t` product (`821a0ad`) |
| 134 to 139 | cpp/uninitialized-local | `.build-linux-release/CMakeFiles/CMakeScratch/*/src.c` | CMake's compiler probe sources; the CodeQL build now runs outside the checkout (`8e9d406`) |

The Audiolib factors were already bounded (frames by the device period or 4096, at most 16
channels, sample rates checked in `setFormat`), so none of these could overflow before the
fix either.

## False positive

| Alerts | Rule | Location | Reason |
|---|---|---|---|
| 92 | cpp/incorrect-allocation-error-handling | `Audiolib/stream.cpp:73` | Null check after `new` inside the `ALIB_VGM_DETECT` macro. Dead code, harmless |
| 24, 25 | cpp/integer-multiplication-cast-to-long | `Puyolib/Animation.cpp:596` | `float` products passed to `sqrt`; no integer arithmetic |
| 120 | cpp/overflow-buffer | `freetype/src/raster/ftraster.c:3275` | `(&buffer)[1]` is the one-past-the-end pointer of a local array, used only as an end marker |
| 133 | cpp/unsafe-strcat | `freetype/src/base/ftrfork.c:894` | The buffer is allocated as `strlen(original) + strlen(insertion) + 1` and receives part of `original`, then `insertion`, then the rest of `original` |
| 131, 132 | cpp/offset-use-before-range-check | `libspng/spng/spng.c:3276` | `sub` has 7 entries and `ri->pass` never exceeds `last_pass` (at most 6) when `sub[ri->pass]` is read |

FreeType and libspng are only linked into `vs2` (ClientNG), not into PuyoVS.

## Used in tests

| Alerts | Rule | Location | Reason |
|---|---|---|---|
| 94 | cpp/path-injection | `Tests/test_animation.cpp:236` | Test reads paths from its own arguments and temp folders |
| 95 to 109 | cpp/path-injection | `Tests/test_audio_stream.cpp` (15 sites) | Same |
| 110 | cpp/path-injection | `Tests/test_replay.cpp:116` | Same |
| 111 | cpp/path-injection | `Tests/test_vorbis_comments.cpp:224` | Same |
| 93 | cpp/path-injection | `Audiotest/main.cpp:189` | Developer tool that plays the file named on its command line; not installed |

## Won't fix: upstream code, not reachable from game input

### SDL 2 (50 alerts)

| Alerts | Rule | Reason |
|---|---|---|
| 4, 5, 6 | cpp/toctou-race-condition | Device nodes under `/dev`, opened by SDL's audio, haptic and joystick backends. Local and trusted |
| 115, 116, 117, 118, 119 | cpp/path-injection | Paths from environment variables (`SDL_PATH_DSP`, `SDL_DISKAUDIOFILE`, game controller mapping files) and `/dev/input`. Set by the local user |
| 126, 127, 128 | cpp/uncontrolled-process-operation | `dlopen` of names from environment variables (`SDL_DYNAMIC_API`, `SDL_VIDEO_GL_DRIVER`). Set by the local user |
| 7 | cpp/non-constant-format | `SDL_hidapijoystick.c:98`, debug packet dump; every caller passes a string literal as the format |
| 26 to 63 (38 alerts) | cpp/integer-multiplication-cast-to-long | Renderer, video, YUV and X11 framebuffer code. PuyoVS uses SDL only for audio and joysticks and draws through Qt, so this code is never called. Products of window and texture sizes |

### FreeType inside SDL_ttf (17 alerts besides the two above)

| Alerts | Rule | Reason |
|---|---|---|
| 64 to 72 | cpp/integer-multiplication-cast-to-long | Font parsing (CID, SFNT, COLR, GX variations, WinFNT, SDF). Only `vs2` links FreeType, and it loads only the fonts shipped in `Assets` |
| 121 to 125 | cpp/suspicious-pointer-scaling | `ttgxvar.c`, `ttinterp.c`; same scope |
| 1, 2, 3 | cpp/comparison-with-wider-type | `winfnt.c`; same scope |

### jsoncpp test runner (5 alerts)

| Alerts | Rule | Reason |
|---|---|---|
| 112, 113, 114 | cpp/path-injection | `jsontestrunner/main.cpp`, jsoncpp's own test program, not linked into the game |
| 129, 130 | cpp/world-writable-file-creation | Same program |

### speex resampler in Audiolib (9 alerts)

| Alerts | Rule | Reason |
|---|---|---|
| 11 to 19 | cpp/integer-multiplication-cast-to-long | `Audiolib/speex/resample.c:401-404,585,588,640,648,661`. Matches upstream speexdsp. Inputs are the resampler's filter length, oversampling factor and channel count, which `Stream::setFormat` bounds (at most 16 channels, rates 8 to 384 kHz) |

### vgmstream (20 alerts)

Only `.wav .vag .dsp .stm .adx .xa` reach vgmstream (`vgmstreamAllowed` in
`Audiolib/stream.cpp`). Every read goes through the bounds-checked STREAMFILE API, so a
wrong offset gives wrong samples or a failed read, not a read outside a buffer.

| Alerts | Rule | Location | Reachable | Reason |
|---|---|---|---|---|
| 87, 88, 89 | cpp/integer-multiplication-cast-to-long | `meta/riff.c:504,728,903` | Yes (`.wav`) | `start_offset + i * interleave` per channel; see "Needs manual check" |
| 77 to 81 | same | `coding/pcm_decoder.c:36,45,56,76,85` | Yes | Sample offset products; same |
| 74, 75 | same | `coding/msadpcm_decoder.c:41,114` | Yes (`.wav`) | Same |
| 83 | same | `layout/interleave_byte.c:57` | Yes | Same |
| 90, 91 | same | `util.c:89,114` | Yes | Same |
| 73, 76, 82 | same | `coding/lsf_decoder.c`, `mtaf_decoder.c`, `sdx2_decoder.c` | No | Codecs only used by meta types whose extensions are not allowed |
| 84, 85, 86 | same | `meta/aax.c`, `meta/brstm.c`, `meta/pc_smp.c` | No | Extensions not allowed |
| 140 | cpp/uninitialized-local | `meta/fsb.c:726` | No | `.fsb` not allowed |

## Needs manual check

- **vgmstream offset products** (alerts 74, 75, 77 to 81, 83, 87 to 91). They multiply
  `int` channel counts, interleave sizes and frame indexes from the file header into
  `off_t`. On a 64-bit Linux build `off_t` is 64-bit but the product is computed in `int`
  first, and signed overflow is undefined behaviour even when the STREAMFILE layer then
  refuses the read. I have not shown a header that reaches the overflow past the existing
  RIFF checks (`393c8bf`, the riff.c 32-bit fix). Confidence that it is exploitable: low.
  This goes with the planned vgmstream update, which replaces these files.
