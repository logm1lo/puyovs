# File parser audit: mods, replays, audio, JSON, updater DBs

Snapshot: commit `4083283` ("Puyolib: harden replay loading and saving"). Line numbers refer to that commit. Everything below comes from reading source. Nothing was compiled, fuzzed or run.

Threat model used: character packs, backgrounds, puyo skins, sound packs, music packs (including `User/Music/*.m3u`), language packs and replays come from other players. Settings.json and `update.ldb` are local files, so issues in them are rated lower.


## Status on 2026-12-08

Fixed: 1 (`8fa991b`), 2 (`cacdcd6`), 3 (`393c8bf`, minimal patch in the vendored riff.c), 4
(`81b4421`), 5 and 6 (`d0e543f`, TinyXML removed), 7 (`b181778`), 8 (`d0e543f` for animation
names, `7fe22d4` for Settings.json names), 9 (`30ce963`), 11 (`649fc1e`, total budget; the
per-frame event scan is still open), 13 (updater removed, `6a934e2`). Open: 10 (image limits,
planned with Qt 6), 12 (ClientNG only).

14 and 15 were found later the same day, while clearing compiler warnings (GCC `-Wtype-limits`
and `-Wmaybe-uninitialized` pointed at them). Both were reproduced with crafted files and are
fixed: 14 (`9e79690`), 15 (`83f2d88`). Their line numbers refer to the parent of the fix, not to
the snapshot above.

## Status on 2026-12-09

The 2007 stb_vorbis copy (`Audiolib/minivorbis.cpp`) is gone (`7a889da`). `.ogg` files are
decoded by libvorbis and libogg: the system libraries on Linux, pinned submodules elsewhere
(`dd101ea`, `f4b0db1`). Findings 1, 14 and 15 and the stb_vorbis items under "Needs manual check"
no longer apply to the code; their tests still run against the new decoder and pass (1 and 15
refused, 14 decodes in full). `fuzz_vorbis` (`6af8637`) found three bugs in libvorbis itself,
listed as 18 to 20.

Finding 10 is fixed with the Qt 6 port: every pack image goes through `loadPackImage`
(`Client/imageload.cpp`), which decodes only PNG and JPEG content, refuses files over 32 MiB, and
reads the size from the header and refuses more than 4096 px on a side before decoding
(`a696349`, `3a15243`). The format check matters more than the finding said: on Plasma, the
installed `kimageformats` plugins (XCF, PSD, EXR, RAW and others) were all reachable from a file
named `.png`.

## Review of the replay fix

`Game::loadReplay` (`Puyolib/Game.cpp:1263-1431`) and `Game::saveReplay` (`Puyolib/Game.cpp:1077-1261`).

What the fix gets right. I tried each of these and could not break it:

- Heap overflow from `uncompress()`: the destination length is now the size of the vector that was allocated (`movCount * sizeof(ControllerEvent)`), and the result must equal it exactly (`Game.cpp:1403-1407`). A file that claims a non-multiple of `sizeof(ControllerEvent)` gets a shorter vector, and zlib returns `Z_BUF_ERROR` on the longer output, so the load fails cleanly.
- Negative sizes, sizes above 64 MiB, and compressed blocks that run past the end of the file are rejected (`Game.cpp:1364-1371`). The sum `dataStart + movSizeComp + mesSizeComp` is done in `std::streamoff` (64-bit) with each term at most `INT_MAX`, so it cannot wrap.
- `numPlayers` is limited to 1..50, `playerType` to HUMAN/ONLINE/CPU, and `character` to `< kNumCharacters`. `PuyoCharacter` is `unsigned char` (`global.h:42`), so a negative value is impossible and the single upper-bound check is enough.
- Unknown `ruleSetType` falls back to `EndlessRuleSet` (`Game.cpp:385-387`). `initialFeverCount` is range-checked in `setRules` (`Game.cpp:398`), and `colors` is clamped.
- Names and recorded messages are NUL-terminated. Recorded messages go through `Player::addMessage`, which calls `net::isAcceptablePlayerMessage` (`Player.cpp:2397-2399`), so a replay cannot reach game logic with messages a network peer could not send.
- On the save side, `net::sanitizeFileComponent` (`NetMessage.cpp:259-290`) keeps only `[A-Za-z0-9_-]`, caps the length at 32, never returns an empty string, and suffixes Windows device names. `..`, `/`, `\`, `C:` and UNC prefixes cannot survive it. The tests cover these cases (`Tests/test_netmessage.cpp:124-131`).
- `m_players[1]` in `saveReplay` with a single player looks out of bounds, but saving only happens for a winner with at least one loser (`Player.cpp:1839`), so one-player saves never reach it.

What is still open:

1. Decompression bomb and CPU exhaustion (Finding 11). The 64 MiB limit applies to each vector, so a 50-player replay can demand about 6.4 GiB, and the playback loops scan every event on every frame.
2. No regression test for the loader. `Tests/` only covers `sanitizeFileComponent`. The repo rules (`CLAUDE.md`) ask for a test or fuzz seed that fails before each security fix. A seed with `vectorSizeMovement = 8` and a block that inflates to 4 KiB would have shown the old heap overflow.
3. `loadReplay` returns `void`. It sets `recording = REPLAYING` and drops the previous network pointer before validating anything (`Game.cpp:1265-1267`), and an early `return` after `initPlayers()` leaves a partly loaded game that the caller still plays. I found no memory-safety problem in this state, but the user gets no error. Listed under "Needs manual check".
4. `saveReplay` does not check that `outfile.open()` succeeded, and it leaks `movcompressed`/`mescompressed` on the `compress()` error paths (`Game.cpp:1210-1215, 1235-1240`). These are robustness bugs, not security bugs.

Verdict: the heap overflow and the save-path traversal are fixed. The remaining replay issue is resource exhaustion (Low).

## Findings

Only items at 80% confidence or higher are listed. Severity assumes the user installs a shared mod or opens a shared replay.

### 1. Heap overflow in Ogg Vorbis comment parsing (minivorbis)

- Location: `Audiolib/minivorbis.cpp:3064-3078` (custom comment reader inside `start_decoder`), `getn` at `:777-792`, `FileStream::read` at `Audiolib/buffer.cpp:278`
- CWE: CWE-190 leading to CWE-122
- Severity: High
- Confidence: 90%
- Scenario: A sound pack ships `User/Sounds/<pack>/drop.ogg` (or a music pack ships any `.ogg`) whose comment header sets the vendor length or a comment length to `0xFFFFFFFF`. `malloc(len + 1)` allocates 0 bytes, then `getn(f, buf, -1)` calls `FileStream::read(buf, SIZE_MAX)` and `fread` copies the rest of the attacker's file into that 0-byte heap block, an overflow whose length and content the attacker controls.
- Also in the same block: `vendor_string_len = 0x7FFFFFFF` overflows `int` in `+ 1` and the `malloc` result is never checked before `memset`. `num_comments` near `0xFFFFFFFF` makes `sizeof(char*) * num_comments` fail or wrap (on 32-bit builds the multiplication wraps and the loop writes past `f->comments`). This custom code was added to the vendored stb_vorbis and is in the same bug class as upstream stb_vorbis CVE-2023-45675 and CVE-2023-45681 ([Ubuntu CVE-2023-45675](https://ubuntu.com/security/CVE-2023-45675), [Ubuntu CVE-2023-45681](https://ubuntu.com/security/CVE-2023-45681)).
- Reach: every `.ogg` sound effect and every music file goes through `Stream::loadFromStream` (`Audiolib/stream.cpp:39-40`). vgmstream is tried first, declines Ogg because `VGM_USE_VORBIS` is off, and the `OggS` magic check then hands the file to `VorbisReader`.
- Minimal fix: read lengths as `uint32_t`, reject any length greater than the bytes left in the packet (or above a fixed cap such as 64 KiB per comment and 1024 comments), check every `malloc`, and change `getn` to take `size_t` and refuse sizes above what remains. Better: replace minivorbis with current libvorbis or patched upstream stb_vorbis and keep a small loop-tag reader on top.

### 2. Language file strings used as printf format strings

- Location: `Client/gamemanager.cpp:332, 388, 403, 589, 602` (`QString::asprintf(tr(...).toUtf8().data(), ...)`), strings come from `Language::translate` (`Client/language.cpp:98-113`)
- CWE: CWE-134
- Severity: High
- Confidence: 90% that the format string is attacker-controlled. I did not check whether the installed Qt 5 `vasprintf` honors `%n`.
- Scenario: A shared language pack sets `"Messages": {"PlayerLeave": "%s%s%s%s%s%s%s%s"}`. When any player leaves the victim's room, `asprintf` reads pointers that were never passed and dereferences them, which crashes the client or prints stack and heap memory into the chat pane. If `%n` is supported it also writes to memory.
- Minimal fix: use positional Qt formatting, `tr("Player %1 left.").arg(peer)`, everywhere a translated string becomes a format. If old `%s` language files must keep working, check that a translation contains exactly the conversion specifiers of the English source and fall back to English if not.

### 3. vgmstream RIFF/WAV parser: infinite loop and divide by zero

- Location: `ThirdParty/vgmstream/vgmstream/src/meta/riff.c:237-319` (chunk loop), `:327` and `:339-340` (divisions), `src/coding/ima_decoder.c:110-117` (`decode_ms_ima`)
- CWE: CWE-835, CWE-369
- Severity: Medium (denial of service on load)
- Confidence: 90%
- Scenario: A character pack ships `Voice/chain1.wav` with a chunk size of `0xFFFFFFF8` (-8 as `off_t`): `current_chunk += 8 + chunk_size` adds 0 and the loop never ends, so the game hangs while loading the character. A `fmt ` chunk with 0 channels divides by zero at `riff.c:327`. MS IMA with `block_size == 4 * channels` and a 1-byte data chunk produces a positive sample count through unsigned wraparound, then divides by zero in `decode_ms_ima` (`ima_decoder.c:117`) during playback.
- Reach: `GameAudio::test` and `GameAudio::play` open every voice `.wav` with `alib::Stream(path)` and the real file name, so `init_vgmstream_riff` accepts the `.wav` extension (`riff.c:208-218`). Backgrounds also ship `.wav` (`Assets/User/Backgrounds/Forest/Animation/ready.wav`), and music folders accept any extension.
- Minimal fix: reject `chunk_size < 0` and chunks that do not advance; require `1 <= channels <= 8`, `block_size > 4 * channels` and `data_size >= block_size` for MS IMA. The real fix is the vgmstream decision in the last section.

### 4. Missing companion audio file causes a null dereference in Audiolib

- Location: `Audiolib/readers/vgmreader.cpp:245-251` (`alib_streamfile_open`) calling `new_alib_streamfile(nullptr)`, which dereferences it at `:185`. `BinaryStream::openUrl` returns `nullptr` when `fopen` fails (`Audiolib/buffer.cpp:240-248`). Triggered from `vgmstream.c:3011` (`try_dual_file_stereo`) and `meta/mus_acm.c` (`exists()`).
- CWE: CWE-476
- Severity: Medium (crash)
- Confidence: 85%
- Scenario: A music pack contains a mono `.dsp`, `.vag` or GENH file whose base name ends in `L`, `R`, `l`, `r`, `_0`, `_1`, `left` or `right` (for example `tower.dsp`). vgmstream tries to open the partner file (`towel.dsp`), the open fails, and the client crashes. A `.mus` playlist naming a missing `.ACM` file does the same.
- Minimal fix: in `alib_streamfile_open`, return `nullptr` when `openUrl` fails and free the struct when `malloc` fails. Also restrict companion opens to the same directory as the original file, because `.mus` contents choose the names (relative traversal).

### 5. animation.xml crashes: null pointers and unbounded recursion

- Location: `Puyolib/Animation.cpp:224` (and `:51, :125, :148, :209`), `:69` and `:160` (`GetText()`), `:583` (`playSound`), `:106-111` and `:426` (auto-created sprites with `sprite == nullptr`, dereferenced at `:618`), `:666` (`updateChildren` recursion)
- CWE: CWE-476, CWE-674
- Severity: Medium (crash on character select or in game)
- Confidence: 90%
- Scenario: A character pack puts a comment inside an `<event>` (`<event start="0"><!-- x --></event>`). `playAnimation` calls `keyFrameChild->ToElement()->Attribute("name")` on every child, `ToElement()` is null for a comment, and the game crashes when the animation plays. The following crash the same way: `<image/>` (a null `GetText()` passed to `std::string`), `<playSound name="nope"/>` (`m_sounds["nope"]` is a null pointer), `<bind parent="ghost" .../>` or `before="ghost"` (creates a sprite with no `Sprite` object, dereferenced in `updateSprites`), and a sprite bound to itself after binding to a root, which recurses until the stack overflows.
- Minimal fix: skip nodes where `ToElement()` is null, check `GetText()`, look sounds and sprites up with `find()` instead of `operator[]`, reject `bind`/`before` targets that were not defined earlier, and detect cycles (or cap depth) in `updateChildren`.

### 6. TinyXML 2.6.2: no depth or size limit, CVE-2021-42260 present

- Location: `Puyolib/tinyxmlparser.cpp:1179-1229` (`ReadValue` to `node->Parse` recursion), `Puyolib/tinyxml.cpp:998-1035` (whole file read with no cap), `tinyxmlparser.cpp:261-283` (`Stamp`), entry `Puyolib/Animation.cpp:33`
- CWE: CWE-674, CWE-400, CWE-835
- Severity: Medium (crash or hang)
- Confidence: 90% for the recursion and size issues, 85% for CVE-2021-42260 (the code matches the vulnerable version; I did not run a PoC)
- Scenario: A 3 MB `animation.xml` made of nested `<a>` elements overflows the stack in the recursive parser and kills the game on character load. A file with a UTF-8 lead byte `0xEF` right before the terminator makes `TiXmlParsingData::Stamp` loop forever.
- Minimal fix: see the TinyXML section. Until then, cap the file size (for example 256 KiB) before `LoadFile` and reject files deeper than a fixed nesting depth.

### 7. Uncaught jsoncpp exceptions from language packs (and Settings.json)

- Location: `Client/language.cpp:87-88, 101, 107`, `Client/settings.cpp:59, 118`, `ThirdParty/jsoncpp/jsoncpp/src/lib_json/json_reader.cpp:156-157`
- CWE: CWE-248
- Severity: Low
- Confidence: 90%
- Scenario: A language pack whose root is `[]`, whose `"Messages"` value is a number, or whose `"LanguageNative"` is an object makes `isMember()` or `asString()` throw `Json::LogicError`. Nesting deeper than 1000 levels makes `Reader::parse` throw `runtime_error`. Nothing catches either, so the client aborts at startup or as soon as the file watcher reloads `Language/`.
- Minimal fix: after parsing, require `isObject()` on the root and on each section, use `isString()` before `asString()`, and wrap `parse` in `try/catch`. Use `Json::CharReaderBuilder` with `stackLimit` set and a file size cap.

### 8. animation.xml and Settings.json paths are not confined to the mod folder

- Location: `Puyolib/Animation.cpp:407-408` (`m_sourceFolder + image`), `:433` (`m_sourceFolder + buffer`), `Puyolib/AssetBundle.cpp:34-42, 56-71` (background, puyo, sfx and character names from Settings.json substituted into paths)
- CWE: CWE-22
- Severity: Low
- Confidence: 95%
- Scenario: `<image>../../../../../../home/user/.ssh/id_rsa.png</image>` or `<file>../../../../somefile</file>` makes the game open any file the user can read and decode it as an image or as audio. Absolute paths and `C:\` or `\\server\share` do not work here because the name is appended to the folder string, so the impact is reading local files and showing them on screen. I found no way to send the data anywhere.
- Minimal fix: reject names containing `..`, `/` or `\` at the start, `:`, or any component equal to `..`. Better, resolve with `std::filesystem::weakly_canonical` and require the result to stay under the mod folder. Apply the same check to the Settings.json names.

### 9. Music playlists accept any path, including UNC paths on Windows

- Location: `Client/playlist.cpp:36-45` (`urlFromString`), `:140-151` (playlist load), `:216-218` (`QFileInfo::exists` in `discover`), `Client/pvsapplication.cpp:18-24`, `Client/musicplayer.cpp:116`
- CWE: CWE-73
- Severity: Low (Medium on Windows if the SMB behaviour below is confirmed)
- Confidence: 80%
- Scenario: A music pack ships `User/Music/Normal.m3u` with the line `\\attacker.example\share\a.ogg` or `file://attacker.example/share/a.ogg`. At startup `discover()` calls `QFileInfo(...).exists()` on it, which on Windows should open an SMB connection and send the user's NTLM hash. I did not test this on Windows. On every OS, `../` entries and absolute paths let a playlist play any readable local file. The scheme branch also turns `http://` entries into URLs, but `toLocalFile()` then returns an empty string, so those entries are never fetched. The doc's note that playlists "fetch URLs" is wrong for music playback; `UrlDispatcher` is only used to read the `.m3u` itself.
- Minimal fix: accept only relative local paths that resolve inside `User/Music/`. Reject schemes, absolute paths, drive letters and anything starting with `//` or `\\`.

### 10. Qt image loading has no size or dimension limits

- Location: `Client/glmanager.cpp:49` and `:62` (`QImage(name)`), `Client/fimagegl.cpp:43`
- CWE: CWE-409, CWE-770
- Severity: Low (memory exhaustion)
- Confidence: 85%
- Scenario: A background pack ships a 2 MB `back.png` that decodes to 16384 x 32768 RGBA (2 GiB). Qt 5 has no default allocation limit (`QImageReader::setAllocationLimit` only exists from Qt 6), and `bindTexture` makes another converted copy, so a few such images run the client out of memory.
- How images are decoded: the Qt client (`Client/`) decodes every image through `QImage(path)`, so through Qt's PNG handler and any installed `imageformats` plugin. The format is picked by file content, not by the `.png` extension, so a file named `icon.png` that is really TIFF, WebP or SVG is decoded by that plugin. libspng is only used by `ClientNG` (`ClientNG/Renderers/Renderer.cpp:12-25`, called from `ClientNG/Scenes/Game/Frontend.cpp:51-71`). Puyolib decodes nothing itself; it calls `Frontend::loadImage`.
- Minimal fix: use `QImageReader`, read `size()` first, reject anything above for example 4096 x 4096 or above a file size cap, and call `setFormat("png")` with `setAutoDetectImageFormat(false)` so only the PNG handler runs.

### 11. Replay decompression bomb and per-frame scans

- Location: `Puyolib/Game.h:36` (`kMaxReplayVectorSize` per vector), `Puyolib/Game.cpp:1412-1413`, `Puyolib/Controller.cpp:98`, `Puyolib/Game.cpp:566-580`
- CWE: CWE-409, CWE-400
- Severity: Low
- Confidence: 85%
- Scenario: A 6.5 MB replay with 50 players, each claiming two 64 MiB vectors of zeros (about 65 KB each compressed), makes the loader allocate and zero about 6.4 GiB; `bad_alloc` is not caught. A smaller replay with 8 million controller events still freezes playback, because `Controller` walks every event on every frame and the message loop never marks `s`/`c` entries as processed.
- Minimal fix: cap the total decompressed size across all players (for example 16 MiB), cap events per player, and require events to be sorted by time so playback can keep an index instead of scanning.

### 12. ClientNG image loader trusts the frontend and libspng blindly

- Location: `ClientNG/Scenes/Game/Frontend.cpp:51-71` (returns `nullptr` for a missing file, `ftell` unchecked), `ClientNG/Renderers/Renderer.cpp:14-24` (no return codes checked, no `spng_set_image_limits`, `out` never freed), `Puyolib/Animation.cpp:408`
- CWE: CWE-476, CWE-252, CWE-401
- Severity: Low (ClientNG only; I could not tell whether ClientNG ships)
- Confidence: 85%
- Scenario: In ClientNG, an `animation.xml` that names a missing image makes `loadImage` return `nullptr`, and `Animation::newSprite` calls `->setFilter()` on it and crashes. Every loaded PNG also leaks its decoded buffer.
- Minimal fix: check `nullptr` at `Animation.cpp:407-408`, check every `spng_*` return, set image limits, and free `out` after upload.

### 13. Updater local database reader

- Location: `Client/updaterldb.cpp:22-35`
- CWE: CWE-190, CWE-252, CWE-400
- Severity: Low (updater is off by default: `ENABLE_UPDATER OFF`, `CMakeLists.txt:35`; `update.ldb` is local)
- Confidence: 85%
- Scenario: `fnLength = 0xFFFFFFFF` wraps `fnLength + 1` to 0. `QIODevice::read` rejects the negative length, so I found no overflow, but a large `fnLength` makes the unchecked `malloc` return null and `memset` crash, and `numEntries = 0xFFFFFFFF` spins for billions of iterations at EOF.
- Minimal fix: cap `numEntries` and `fnLength`, check `dataStream.status()` after each read, use `QByteArray` instead of `malloc`.

### 14. stb_vorbis reads 4 GiB past the segment table on an empty Ogg page

- Location: `Audiolib/minivorbis.cpp:856` (`uint32 ... i`) and `:881` (`for (i=f->segment_count-1; i >= 0; --i)`) in `start_page_no_capturepattern`, at `9e79690^`
- CWE: CWE-125 (the unsigned loop index makes `i >= 0` always true)
- Severity: Medium (crash from a shared file)
- Confidence: 95% (reproduced: UBSan reports index 4294967295 for `segments[255]`, and the hardened build dies)
- Scenario: A music or sound pack ships an `.ogg` with a page that has no segments, which RFC 3533 allows, or a page whose segments are all 255. The backwards search starts at or wraps to index 4294967295 and reads about 4 GiB past `segments[]`, so the client crashes when the file is played.
- Reach: same as finding 1, every `.ogg` goes through `VorbisReader`.
- Fix: signed index. An empty page also used to feed a stale `segments[0]` to the packet reader; it now counts as used up and the reader moves to the next page. Test: `Tests/data/empty_page.ogg` and `empty_page_audio.ogg` must decode to the same frame count as `allclear.ogg`.

### 15. stb_vorbis divides by zero on a floor with repeated X values

- Location: `Audiolib/minivorbis.cpp:1544` (`base = dy / adx` in `draw_line`), `:3342-3348` (no repeat check after the `qsort`, `int low,hi;` left unset by `neighbors`), used at `:2707-2710`, at `83f2d88^`
- CWE: CWE-369, CWE-457
- Severity: Medium (crash from a shared file)
- Confidence: 95% (reproduced: UBSan reports the division, the hardened build exits with SIGFPE)
- Scenario: A sound pack ships an `.ogg` whose setup header repeats a floor1 X value, which the Vorbis spec forbids but the decoder did not check. Two points then share an x and `draw_line` divides by zero, killing the client; the repeated point also gets an uninitialized neighbour index from the stack.
- Fix: from current stb_vorbis (1.25): refuse the setup header when the sorted X list has a repeat, and initialize `low`/`hi`. Test: `Tests/data/floor1_dup_x.ogg` (first floor1 X value of `allclear.ogg` set to 0) must be refused.

### 16. vgmstream RIFF size checks overflow where off_t is 32 bits

- Location: `ThirdParty/vgmstream/vgmstream/src/meta/riff.c`, `current_chunk+8+chunk_size` in `parse_adtl` and in the RIFF and RIFX chunk walks, and `riff_size+8` in both truncation checks, at `3baced7^`
- CWE: CWE-190
- Severity: Medium on Windows (walk at negative offsets from a shared file); none on 64-bit Linux
- Confidence: 85% for the overflow (MSVC's `off_t` is a 32-bit `long`); what the negative-offset reads then do in each streamfile was not traced
- Scenario: A character or music pack ships a `.wav` with a chunk size near `INT_MAX`. On a Windows build the end check wraps negative and passes, and the parser keeps reading chunk headers at negative offsets. `riff_size+8` also wraps in 32-bit unsigned arithmetic on every platform for sizes from `0xFFFFFFF8`, which on Linux only skipped the chunk walk.
- Fix: compare by subtraction on values already known to be in range. Tests in `test_audio_stream` (chunk size `0x7FFFFFF8` in the main walk and in adtl, `riff_size` `0xFFFFFFF8`) pass on the old code on Linux; Windows CI runs them.

### 17. vgmstream dual-file stereo writes one byte past its name buffer

- Location: `ThirdParty/vgmstream/vgmstream/src/vgmstream.c` `try_dual_file_stereo`, the `memmove` that turns `left` into `right` in `char filename2[260]`, and the suffix `memcmp` before it, at `c74e4b3^`
- CWE: CWE-121 (one NUL byte past a stack buffer), CWE-127 (the compare could read before the buffer)
- Severity: Medium (stack corruption from a shared file; the byte written is always NUL)
- Confidence: 95% (reproduced: ASan reports a stack-buffer-overflow in `try_dual_file_stereo`)
- Scenario: A music pack ships a mono VAGp (`.vag`) or DSP file whose name ends in `left`, at many name lengths so that one of them gives a full path of exactly 259 bytes, which alib accepts. vgmstream rewrites the name to `...right` for the companion file, which needs 261 bytes, and the terminator lands one byte past `filename2`.
- Fix: skip the rewrite when the longer name does not fit, and compare a suffix only when it fits before the extension. Test: `test_audio_stream` opens a mono VAGp file as `...left.vag` at 258 and 259 bytes; the old code fails under the ASan preset.

### 18. libvorbis decodes with zeroed codebooks after a failed decoder setup

- Location: `ThirdParty/vorbis/vorbis/lib/block.c:283-291` (`abort_books` in `_vds_shared_init` keeps `ci->fullbooks`), `:235` (`if(!ci->fullbooks)` skips the rebuild on the next init), divide at `lib/res0.c:661`; libvorbis 1.3.7 and master `c2aa86b0`
- CWE: CWE-369
- Severity: Medium (crash from a shared file, every platform, including the system library on Linux)
- Confidence: 95% (reproduced: UBSan reports the division in the fuzz build; `test_vorbis_comments` dies with SIGFPE against the system libvorbis 1.3.7)
- Scenario: A sound or character pack ships an `.ogg` with a codebook that fails decoder setup, so the first read stops with an error and libvorbis keeps zeroed codebooks. When the sound effect plays again (`reset()` seeks to the start) or music loops, the second setup uses those books and divides by a dimension of 0, killing the client.
- Fix (`61ca1b5`): `VorbisReader` stops calling libvorbis after a decode error other than a hole, or a failed seek; the bundled `block.c` also frees `fullbooks` on that path. Either is enough alone. Test: `Tests/data/zero_book_reinit.ogg` in `test_vorbis_comments`, also a fuzz seed.

### 19. libvorbis leaks the serial number list when a chained file fails to open

- Location: `ThirdParty/vorbis/vorbis/lib/vorbisfile.c:571-582` (`_bisect_forward_serialno`: `return` without freeing `next_serialno_list`, and `vi`/`vc` after a failed recursive call); libvorbis 1.3.7 and master `c2aa86b0`
- CWE: CWE-401
- Severity: Low (a few bytes per Ogg BOS page, once per load, bounded by the 64 MiB file cap)
- Confidence: 95% (reproduced: LeakSanitizer in the fuzz build and against the system libvorbis)
- Scenario: A pack ships an `.ogg` made of several chained links where a later link's headers are broken. Opening it fails and leaks the list of serial numbers read so far; loading it repeatedly grows memory slowly.
- Fix (`10d3407`): the bundled `vorbisfile.c` frees all three on those paths. The system library on Linux still leaks. Seed: `fuzz/corpus/vorbis/leak_serialno_list`.

### 20. libvorbis seeks with a stale Ogg page before the first granule position

- Location: `ThirdParty/vorbis/vorbis/lib/vorbisfile.c` `ov_pcm_seek_page`, the "beginning-of-stream" fallback after the bisection (`ogg_stream_pagein(&vf->os,&og)`, line 1585 in master `c2aa86b0`), crash in libogg `src/framing.c:801`; libvorbis 1.3.7 and master with libogg 1.3.6
- CWE: CWE-825 (the `ogg_page` points into sync buffer memory that later reads replaced), leading to CWE-125 and a negative `memmove`
- Severity: Medium (crash from a shared file, every platform, including the system libraries on Linux)
- Confidence: 95% (reproduced: ASan negative-size-param in the system `libogg.so`, segfault in the hardened build)
- Scenario: A sound pack ships an `.ogg` whose pages make the bisection read more data after the page it keeps, so that page's header bytes change before they are used. When the sound plays again, `reset()` seeks to 0, libogg gets lacing values that do not match the body, and the client crashes or decodes from memory past the page.
- Fix (`85315cc`): `VorbisReader` no longer calls `ov_pcm_seek`; it seeks with `ov_raw_seek` to the start and decodes forward, as the old reader did. Test: `Tests/data/stale_page_seek.ogg` in `test_vorbis_comments`, plus checks that seeks stay sample exact. Also a fuzz seed.

### 21. The import from an older folder follows NTFS junctions

- Location: `Client/importdata.cpp` `importUserContent` (Windows only)
- CWE: CWE-59
- Severity: Low to Medium (Windows only; the user has to pick a crafted old folder in the one-time import dialog; files are copied locally, not sent anywhere)
- Confidence: 95% (reproduced: the junction case in `test_importdata` fails in CI run 48477712158 on Windows)
- Scenario: An old Puyo VS folder, for example one shared as an archive or one another local account can write to, holds `User\Characters\x` as a junction to `C:\Users\victim\Documents`, which any user can create without admin rights. Qt 6 does not report a junction as a symlink and the recursive iterator descends into it, so the import copies everything there into the PuyoVS data folder; a junction to `C:\` walks the whole drive, since skipped entries don't count toward the file limit.
- Fix: the import walks each folder by hand and accepts an entry only when its real path, from `std::filesystem::canonical` (`GetFinalPathNameByHandleW` with MSVC), is its folder's real path plus its own name. Anything that redirects is skipped and never entered: symlinks, junctions, mount points, and links back to a parent folder, which would otherwise make the walk go round until the path got too long. `User` and each `User/<sub>` are checked the same way. The first attempt (`45da210`) used `QFileInfo::canonicalFilePath`, which does not help: on Windows Qt resolves only components it reports as symlinks, and it reports a junction as a junction (`JunctionType`), not a symlink, so the check passed in CI run 48479904227. Tests: in `test_importdata`, on Windows a junction to an outside folder, a junction back to its own folder, and junctions as `User` and as `User/Characters`; on both systems symlinks, including a loop.

## Needs manual check

- Findings 18 to 20 were not checked against the xiph/vorbis issue tracker, so whether upstream knows about them is unknown. Reporting them is an outward step for the maintainer of this fork to decide.
- libvorbis `_fetch_headers` looks up each BOS page's serial number in a list with a linear search (`_lookup_page_serialno`), which is quadratic in the number of BOS pages in one link. A 64 MiB file of minimal BOS pages could stall loading for a long time. Not measured; a smaller file cap for sound effects would bound it.
- The bundled libvorbis carries two local fixes (`ThirdParty/vorbis/config.cmake`). The system library on Linux does not; `VorbisReader` covers findings 18 and 20 there, not 19. Finding 20 is not patched in the bundled copy either, since the reader does not use `ov_pcm_seek`.

- `Puyolib/tinyxmlparser.cpp:539-543`: CVE-2023-34194 aborts only in builds without `NDEBUG`. `PKGBUILD:15` uses `-DCMAKE_BUILD_TYPE='None'`, and a CMake build with no build type also leaves asserts on. Check what the shipped Windows and Flatpak builds use.
- `ClientNG/Renderers/Renderer.cpp:18-24`: when `spng_decoded_image_size` fails, `outSize` is uninitialized and `upload()` then reads `width * height * 4` bytes from a buffer of random size (heap over-read). This depends on libspng not writing `*len` on error. The libspng submodule (pinned `adc94393`) is not checked out in the snapshot, so I could not confirm it.
- Vendored vgmstream warnings under clang (it is built with its own flags, so they do not fail the build): `src/coding/xa_decoder.c:66` shifts the negative constant `-32768` (undefined in C, folded as expected by GCC and clang, not input-dependent); `src/meta/fsb.c:580` and `:730` test `mp3ID&0x7FF != 0x7FF`, which is `mp3ID & 0` and never fails, but FSB is not one of the six formats vgmstream may open. Both go away with the vgmstream update.
- Moot since `7a889da` (stb_vorbis removed): `Audiolib/minivorbis.cpp` `vorbis_analyze_page`: the granule position is assembled with `header[9] << 16` instead of `<< 24` (fixed upstream). Only the `stb_vorbis_seek` path calls it, and Audiolib only uses `stb_vorbis_seek_start` and `stb_vorbis_seek_forward`, so it looks unreachable. Left for the decoder replacement.
- Moot since `7a889da`: `Audiolib/minivorbis.cpp`: the other 2023 stb_vorbis bugs (CVE-2023-45676 to 45680, 45682, and Talos CVE-2023-47212) were not checked one by one against this modified copy.
- `Audiolib/stream.cpp:121-127`: a Vorbis or vgmstream sample rate that is 0, negative or very large gives a negative or huge `fullLengthIn`, then `new float[...]`. Not traced through `Resampler`.
- The rest of the vendored vgmstream. Music folders take every file (`Playlist::discover` has no extension filter), so all ~230 metas from 2012 are reachable. I only read RIFF, MS IMA, dual-file stereo and `.mus`. Old metas such as `pc_sob.c:21` also open files directly through stdio, bypassing Audiolib.
- `Game::loadReplay` early returns: the game stays in REPLAYING mode with partly loaded players. I found no memory corruption, but did not trace every later use.
- `Puyolib/Player.cpp:550` and `AssetManager::getAnimationFolder`: when no animation folder exists the folder is `""`, and `Animation::init` loads `./animation.xml` from the working directory instead of failing. Probably harmless, but it is not a clean failure.
- Empty character slot: in the Qt client, `User/Characters//icon.png` fails cleanly (`FImageGL::error()` is true and `AssetManager` logs it). In ClientNG the `nullptr` return reaches other callers besides `Animation`; not all were checked.
- `Client/updatedialog.cpp:217-225`: file names from the server's `update.udb` are used as write paths with no traversal check, and nothing is signed. The server can replace executables anyway, so the extra risk only matters once signing is added.
- `Puyolib/Animation.cpp:530`: `sscanf` failure leaves the colour ints uninitialized (UB, low impact). `Puyolib/Game.cpp:389`: `marginTime * 60` can overflow `int` from a replay (UB, low impact).
- `Audiolib/minimp3.c` is compiled but nothing calls it. Consider removing it.
- No archive extraction exists in the client (no zip, miniz or libarchive code), so zip slip does not apply today. If mod installation from archives is added, it needs a path check.

## TinyXML

Vendored version: 2.6.2 (`Puyolib/tinyxml.h:92-94`), built with `TIXML_USE_STL`. The only caller is `Animation::init` (`Puyolib/Animation.cpp:33`), for character `Animation/animation.xml`, background `Animation/animation.xml` and `ready.xml`.

CVE-2021-42260 (infinite loop in `TiXmlParsingData::Stamp`): applies. `tinyxmlparser.cpp:261-283` is the unpatched code. In the `TIXML_UTF_LEAD_0` case with UTF-8 encoding, when `*(p+1)` or `*(p+2)` is 0 the inner `if` does not advance `p` and there is no `else`, so `while (p < now)` never ends. `Stamp` runs on every load because `TiXmlDocument::Parse` always creates a `TiXmlParsingData` (`:731`) and the default tab size is 4. Distribution patches add `else { ++p; ++col; }`.

CVE-2023-34194 (reachable assertion in `StringEqual`): the code is present and reachable. `TiXmlDeclaration::Parse` (`:1594-1627`) calls `SkipWhiteSpace` and then `StringEqual(p, "version", ...)` without checking `*p`, so `<?xml version="1.0" ` at end of file reaches `assert(0)` at `:543`. With `NDEBUG` it returns false and the loop exits, so Release builds are not affected. Builds without `NDEBUG` abort (see the PKGBUILD note above).

Other TinyXML weaknesses that matter here: no nesting limit (Finding 6), no file size limit, the whole document stays in memory, and `Animation::playAnimation` walks the DOM on every frame.

Recommendation: stop using TinyXML 1.

- Preferred: parse `animation.xml` once into a plain C++ structure (sprites, paths, sounds, events) and have `Animation` read only that structure. Puyolib has no Qt dependency today (`Puyolib/CMakeLists.txt` links only `ZLIB::ZLIB`), so the XML parsing can live in the Qt client with `QXmlStreamReader` (part of Qt Core, already linked) and be passed in through the `Frontend` interface. `QXmlStreamReader` is a pull parser with no recursion, so depth is whatever the loader allows; enforce a file size cap (256 KiB), a depth cap (for example 16) and an element cap (for example 10,000).
- If Puyolib must stay Qt-free, use a maintained small parser instead. tinyxml2 (zlib license) has a nesting limit in recent releases; check the exact version and pin it, per the repo's dependency rule. Apply the same size and count caps.
- Either way, ClientNG would need its own path: it does not link Qt.

## vgmstream

### Which revision is vendored

`ThirdParty/vgmstream/vgmstream` is the hcs-era SVN code, most likely SVN r992 (2012-08-24, upstream git `a4bb71f`, "DSP SCD support for DQX"). Evidence:

- Layout is `src/{coding,layout,meta}` with `streamfile.c` and `vgmstream.c` at the top. The modern `src/base`, `src/util` and `src/coding/libs` directories are missing. `readme.txt` is the old hcs readme ("test.exe", external `libg7221_decode.dll`).
- It has XNBm (`init_vgmstream_xnbm` in `meta/riff.c:705`, added in r987 on 2012-08-20), 2PFS (r984/r985, 2012-08-15/16), and DSP in SCD (`meta/sqex_scd.c:212-226`, r992).
- It lacks CWAV for 3DS (r993, 2012-08-28), the AKB/MP4 work (2012-08-30), and the 2013-05-27 change that raised the 260-byte path limit (`try_dual_file_stereo` still uses `char filename[260]`).
- Commit dates from the upstream history: [ps2_2pfs.c history](https://api.github.com/repos/vgmstream/vgmstream/commits?path=src/meta/ps2_2pfs.c), [ps3_vawx.c history](https://api.github.com/repos/vgmstream/vgmstream/commits?path=src/meta/ps3_vawx.c), [commits 2012-07-15 to 2012-08-29 with SVN ids](https://api.github.com/repos/vgmstream/vgmstream/commits?since=2012-07-15T00:00:00Z&until=2012-08-29T00:00:00Z).
- Build: `ThirdParty/vgmstream/vgmstream/CMakeLists.txt` compiles 231 meta files plus all decoders and layouts. `VGM_USE_VORBIS`, `VGM_USE_MPEG` and `VGM_USE_G7221` are commented out (`src/vgmstream.h:18-21`), so Ogg, MPEG and G.722.1 decoding through vgmstream are compiled out.

Latest upstream is r2168 (2026-10-25), whose notes say it "includes multiple security fixes" ([releases](https://github.com/vgmstream/vgmstream/releases)).

### 2026 CVEs

Sources: [OpenCVE vendor list for vgmstream](https://app.opencve.io/cve/?vendor=vgmstream), [CVE-2026-144895 detail](https://app.opencve.io/cve/CVE-2026-144895), [Debian tracker CVE-2026-110660](https://security-tracker.debian.org/tracker/CVE-2026-110660), [r2168 release](https://github.com/vgmstream/vgmstream/releases/tag/r2168).

| CVE | Component (upstream) | Compiled in here? | Reachable from Audiolib? | Fixed in | Source |
|---|---|---|---|---|---|
| CVE-2026-110660 | G.722.1/Siren14 bit reader, `g7221_lib.c` | No. Only the old `coding/g7221_decoder.c` exists and its body is inside `#ifdef VGM_USE_G7221`, which is off | No | Not stated in record | [Debian](https://security-tracker.debian.org/tracker/CVE-2026-110660) |
| CVE-2026-144895 | PSB `decode_key`, `src/util/m2_psb.c` | No (file does not exist) | No | r2168 (commit `7eb768e`) | [OpenCVE](https://app.opencve.io/cve/CVE-2026-144895) |
| CVE-2026-144890 | Relic codec `unpack_frame`, `src/coding/libs/relic_lib.c` | No | No | r2168 | [OpenCVE list](https://app.opencve.io/cve/?vendor=vgmstream) |
| CVE-2026-144891 | `acb_cat`, `src/meta/acb.c` | No | No | r2168 | same |
| CVE-2026-144892 | `v_strcat`, `src/meta/audiopkg.c` | No | No | r2168 | same |
| CVE-2026-144893 | `get_falcom_looping`, `src/meta/dec.c` | No | No | r2168 | same |
| CVE-2026-144894 | `build_readable_sab_name`, `src/meta/sqex_sead.c` | No | No | r2168 | same |
| CVE-2026-144889 | `vgmstream_tags_reset`, `src/base/tags.c` | No | No | r2168 | same |
| CVE-2026-144888 | `fopen_win`, `src/base/streamfile_stdio.c` | No (old `streamfile.c` has no `fopen_win`; Audiolib uses its own STREAMFILE) | No | r2168 | same |
| CVE-2026-105251 | `ps_find_padding`, `src/coding/psx_decoder.c` | `psx_decoder.c` yes, `ps_find_padding` no | No | r2168 (named in release notes) | same, [r2168](https://github.com/vgmstream/vgmstream/releases/tag/r2168) |
| CVE-2026-105250 | `decode_ms_ima` divide by zero, `src/coding/ima_decoder.c` | Yes. `decode_ms_ima` exists (`coding/ima_decoder.c:105`) with its own divide by zero (`:110-117`) | Yes, through `.wav` (Finding 3). The CVE was filed against r2117 code, but the same bug is in this copy | Not stated in record | same |
| CVE-2026-105249 | `make_group_random` UAF, `src/meta/txtp_process.c` | No | No | Not stated | same |
| CVE-2026-105248 | `txtp_parse` OOB write, `src/meta/txtp_parser.c` | No | No | Not stated | same |
| CVE-2026-92881 | `init_vgmstream_awb_memory`, `src/meta/awb.c` | No | No | Not stated | same |
| CVE-2026-92880 | `vadpcm_read_coefs_be`, `src/coding/vadpcm_decoder.c` | No | No | Not stated | same |
| CVE-2026-92879 | `parse_mus` resource use, `src/meta/mus_acm.c` | `mus_acm.c` yes, `parse_mus` no (older `init_vgmstream_mus_acm`) | `.mus` is reachable from the music folder; whether the old code has the same resource bug was not checked | Not stated | same |
| CVE-2026-86514 | `sscanf` stack overflow, `src/meta/txth.c` | No | No | Not stated | same |
| CVE-2026-86515 | `add_entry` resource use, `src/meta/txtp_parser.c` | No | No | Not stated | same |

So the 2026 CVEs mostly do not apply, because this copy is 14 years older than the code they describe. That does not make it safer: it has none of the hardening added since 2012, and the RIFF, MS IMA and dual-file bugs above are examples of what it does have.

### What PuyoVS actually needs

- Sound effects: `.ogg` (`AssetBundle.h`, `%sfx%/*.ogg`), handled by minivorbis (libvorbis since `7a889da`), not vgmstream.
- Character voices and background animation sounds: `.wav` (`Voice/*.wav`, `Assets/User/Backgrounds/Forest/Animation/ready.wav`).
- Music: the file dialog offers `*.ogg *.logg *.wav *.vag *.dsp *.stm *.adx *.xa` (`Client/settingsdialog.cpp:375-381`), but `Playlist::discover` adds every file in `User/Music/Normal` and `User/Music/Fever` regardless of extension.

### Recommendation

Do both of these:

1. Limit the input. Add an extension allowlist (`ogg`, `logg`, `wav`, `vag`, `dsp`, `stm`, `adx`, `xa`) in `Playlist::discover`, in playlist loading, and before Audiolib hands a file to vgmstream. Route `.ogg`/`.logg` straight to the Vorbis reader and never to vgmstream.
2. Replace the 2012 copy with r2168 or later, built from a trimmed format list. Upstream registers formats in one table; keep only the metas for the extensions above (in r992 that is 16 files: `riff.c`, `ps2_vag.c`, `nub.c`, `ngc_dsp_std.c`, `ngc_dsp_ygo.c`, `ngc_dsp_konami.c`, `ngc_nst_dsp.c`, `ngc_dsp_mpds.c`, `rs03.c`, `thp.c`, `Cstr.c`, `ps2_jstm.c`, `adx_header.c`, `psx_cdxa.c`, `maxis_xa.c`, `ea_header.c`; map them to their current names) plus their decoders (PCM, MS ADPCM, IMA, PSX, NGC DSP, ADX, XA). Leave out TXTP/TXTH, AWB/ACB, PSB, G.722.1, Relic, SEAD and AUDIOPKG, which covers every 2026 CVE without a listed fix. Disable dual-file stereo or keep it but fix `alib_streamfile_open` (Finding 4).

A smaller option is to drop vgmstream from the sound-effect path altogether and keep it only for music. Whichever is chosen, pin the upstream tag and record it in `README.md`, since the current copy has no version anywhere.

## Self-review

Changes made after a second pass:

- The playlist finding (now 9) was Medium. The Windows SMB step is inferred from Qt's documented UNC handling and was not tested, so it is now Low with a note.
- The ClientNG libspng finding was Medium. The over-read depends on libspng code that is not in the snapshot, so that part moved to "Needs manual check" and the finding (now 12) keeps only the verified null dereference and leak, at Low.
- The updater `.ldb` length wrap looked like a heap overflow at first. `QIODevice::read` rejects negative sizes, so it is now described as a crash or hang only.
- CVE-2023-34194 was moved out of Findings to "Needs manual check", because whether it fires depends on build flags I could not confirm for the shipped builds.

Not verified:

- Nothing was built, run, fuzzed or tested with a PoC file. Every scenario is from reading code.
- Whether Qt 5's `QString::vasprintf` writes for `%n` (Finding 2).
- Windows behaviour for UNC paths in `QFileInfo::exists` and `fopen` (Finding 9).
- The libspng source (submodule not checked out), so its error-path behaviour.
- Which Qt `imageformats` plugins ship with the Windows, macOS and Flatpak builds.
- Whether ClientNG is shipped to users.
- The vgmstream revision is r992 by file evidence; local edits by PuyoVS maintainers after import were not diffed against upstream r992.
- jsoncpp is at `1.9.0-178-g69098a1`; I read its reader and value code but did not check it for its own CVEs.

Counts: High 2, Medium 4, Low 7.
