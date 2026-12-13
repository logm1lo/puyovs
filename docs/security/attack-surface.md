# Attack surface

Baseline: upstream `puyonexus/puyovs` commit `13b628c` (2026-05-17). Line numbers refer to that
commit and will drift as fixes land. Items marked [inferred] were not confirmed by reading the code.

## 1. Where external data enters

| # | Source | Entry point | Parser / handler |
|---|---|---|---|
| N1 | ENet UDP from server (port 2424) | `PVS_ENet/PVS_Client.cpp` `receive()` | `PVS_ENet/PVS_Packet.cpp` `packetReader` (`getString` :398, `getValue`, `getChars`) |
| N2 | Server messages, subchannels 0 to 11 (`Client/netclient.h:25-36`) | `Client/mainwindow.cpp:538-728` | `QString::split('|')` then indexed access |
| N3 | Channel messages from other players (relayed by server) | `Client/gamemanager.cpp:361-700` | split on `|`, then `Puyolib/Player.cpp` `getUpdate` (:2484 `sscanf`), `s|`/`c|` (:1023, :1095), `Field.cpp:717-734`, `MovePuyo.cpp:1030` |
| N4 | Channel/room descriptions written by any client | `Client/mainwindow.cpp:257-286` | `key:value|...` split, indexed `subitem[1]` |
| N5 | Chat text, user names, room names | `Client/chatroomform.cpp`, `chatwindow.cpp` | Escaped for normal chat (`chatwindow.cpp:65`, `chatroomform.cpp:274`), not for the challenge link (:678) |
| N6 | MOTD and kick text from server | `Client/startupdialog.cpp:9` (`setHtml`), `mainwindow.cpp:706` | Rich text; link clicks go to `QDesktopServices::openUrl` (:34) with any scheme |
| N7 | HTTPS server list | `Client/mainwindow.cpp:986-990`, parsed :1123-1141 | Line split |
| N8 | Updater HTTPS (`upd.puyovs.com`) | `Client/updatedialog.cpp:138-147, 274` | `updaterudb.cpp`, `updaterldb.cpp` (no signature, server-chosen write paths) |
| N9 | Playlist URLs (http/https/any scheme) | `Client/playlist.cpp:37-66` `UrlDispatcher::openUrl` | Bytes go to the audio readers (F5) |
| F1 | Replay files `.rvs` (shared between players) | `Puyolib/Game.cpp:1259-1395` `loadReplay` | Hand-rolled binary reader + zlib `uncompress` |
| F2 | Character `animation.xml` (mod packs) | `Puyolib/Animation.cpp:33` `m_doc.LoadFile` | TinyXML 2.6.2 (`Puyolib/tinyxml*.cpp`) |
| F3 | Image names inside `animation.xml` | `Puyolib/Animation.cpp:69-71` `newSprite(spriteName, imageName, ...)` | Path joined to the mod folder [inferred: no `..` check] |
| F4 | Images (characters, backgrounds, puyo skins) | `Puyolib/AssetBundle.*`, `Client/fimagegl.cpp` | Qt image plugins / libspng [inferred split] |
| F5 | Music and sound files | `Audiolib/readers/vgmreader.cpp:37`, `vorbisreader.cpp`, `pcmreader.cpp` | vgmstream (vendored, unversioned, ~290 C files); `.ogg` through libvorbis/libogg (system or pinned submodules, since `7a889da`) |
| F6 | Language JSON | `Client/language.cpp:21` | jsoncpp; strings later used as `asprintf` formats (`gamemanager.cpp:331,387,402,580,593`, `mainwindow.cpp:970`) |
| F7 | `Settings.json` | `Client/settings.cpp:38` | jsoncpp |
| F8 | `update.ldb` / `update.udb` | `Client/updaterldb.cpp:103-105`, `updaterudb.cpp:7-75` | Unbounded `malloc` from file length field |
| E1 | Command-line arguments | `Client/main.cpp:89-112` | `--remove-cruft <paths>` deletes given files (updater only) |

## 2. Network messages and handlers

Packet layer (`PVS_ENet/PVS_Packet.h:10-25`): one type byte, big-endian ints, NUL-terminated strings.
Types PT_CONNECT=1 to PT_CHANGESTATUS=16, all sent reliable on ENet channel 0.

| Message | Handler | Fields read | Checks today |
|---|---|---|---|
| PT_MESSERVER login reply `ok:N`, `passfail`, `namefail`, `tempBanned|secs` | `mainwindow.cpp:538-591` | split tokens | partial |
| Ranked count | `mainwindow.cpp:716-722` | `list[1..2]` | needs 3 tokens, not checked |
| Match `match|room|opp|rating|dev|W|L|maxwins` | `gamemanager.cpp:649-700` | 8 tokens | count checked |
| Channel game messages (`CHANNEL_GAME`=3): `select|`, `choice|`, `update|`, `spectate|`, `s|`, `c|`, moves | `gamemanager.cpp:435-532`, `Player.cpp:1023,1095,2484-2531`, `Field.cpp:717-734`, `MovePuyo.cpp:1030-1040` | indexes, counts, `%s` strings | mostly none |
| Room description `key:value|...` | `mainwindow.cpp:257-286`, `common.cpp:101-102` (`Nplayers`) | `subitem[1]`, player count | none |
| Peer join/leave, name change | `PVS_Client.cpp:380-440` | peer id, name | null deref on unknown name (:434-436) |

## 3. Files read

| Type | Loader | Size checked | Path checked |
|---|---|---|---|
| Replay `.rvs` | `Game.cpp:1259` | No (sizes trusted, :1351-1384) | n/a (user picks file) |
| `animation.xml` | `Animation.cpp:33` | No | sprite image names not confined (F3) |
| Images | AssetBundle / Qt | No max dimensions [inferred] | asset table, lowercase names (`AssetBundle.h:186-281`) |
| Music / sounds | Audiolib readers | No | playlist entries can be URLs (N9) |
| Language JSON, Settings.json | jsoncpp | No | fixed names |
| `update.ldb` / `.udb` | updater | No | server-supplied paths |

## 4. Files written, code loaded, processes started

- Replays: `Game.cpp:1074-1128` `saveReplay`, file name built from opponent names (`m_previousName`), no sanitizing. Path traversal.
- Chat logs: `chatroomform.cpp:56` writes under `applicationDirPath()+"/User/Logs/"`.
- Settings: `settings.cpp:187`, `pvsapplication.cpp:36-37`.
- Music folders created: `pvsapplication.cpp:43-45`.
- Updater: writes server-named files (`updatedialog.cpp:222-224, 319-333`), self-elevates with `gksu`/`osascript` (`:44-105`), `QProcess::startDetached` (:261).
- DLL load: `Inputlib/drivers/dinputdriver.cpp:162` `LoadLibraryW(L"DINPUT8.DLL")` (relative name, Windows search order applies).
- Qt plugins (platforms, imageformats) located by Qt's default rules [inferred: no explicit plugin path].

## 5. Trust boundaries

```mermaid
flowchart LR
  subgraph Local machine
    C[PuyoVS client]
    M[(User/ mods, replays, music)]
    S[(Settings.json, language JSON)]
  end
  SRV[Legacy server bayoen.fr / ds-net.jp<br/>ENet UDP 2424, no encryption]
  P[Other players]
  U[upd.puyovs.com<br/>updater, off by default]
  L[puyovs.com servers.txt]
  W[Any URL in a playlist]
  P -- game, chat, names, room descriptions --> SRV
  SRV -- relays everything, assigns nothing --> C
  C -- login: user + unsalted MD5 --> SRV
  U -- update.udb, files --> C
  L -- server list --> C
  W -- audio bytes --> C
  M -- replays, animation.xml, images, audio --> C
  S --> C
```

Players never talk directly: every game message goes through the server, which in the public
`PVS_Server` code trusts the sender id written inside the packet (`PVS_Server.cpp:150-328`).
Whether the closed server does the same is unknown.

## 6. Ten riskiest locations

1. `Puyolib/Player.cpp:2484-2504`: `sscanf("%s")` into 500-byte stack buffers from any peer's `spectate|` message. Stack overflow, likely code execution.
2. `Puyolib/Player.cpp:1023,1095,1156-1160`: peer-sent spice index writes past `m_spice[5]`.
3. `Puyolib/Game.cpp:1351-1384`: replay loader decompresses more bytes than it allocated. Heap overflow from a shared file.
4. `PVS_ENet/PVS_Packet.cpp:398`: `strlen` before the NUL check, heap over-read on every string field.
5. `Client/mainwindow.cpp:263-283`: unchecked `subitem[1]` on room descriptions any client can set. Crashes every lobby user.
6. `Puyolib/Game.cpp:1103,1128`: replay file name from opponent names, path traversal on save.
7. `Client/gamemanager.cpp:435-528` and `RuleSet.cpp:338`: unchecked token access and character id indexing `chainBonusNormal[24][24]`.
8. `PVS_ENet/PVS_Client.cpp:298,358,489,434`: missing `break`s and null dereference on peer events.
9. `Puyolib/Animation.cpp:33` + `tinyxml*`: TinyXML 2.6.2 with CVE-2021-42260 on mod pack XML.
10. `Client/startupdialog.cpp:9,34`: server HTML with link opening of any scheme.

## 7. Status on 2026-12-08 (branch `hardening/phase1`)

Line numbers in sections 1 to 6 refer to the baseline. Commit ids below are on this branch. Each
fix has a test in `Tests/` or a fuzz target in `fuzz/` that fails on the code before it, except
where the table says otherwise.

| Entry | Status | Commits |
|---|---|---|
| N1 ENet packets | Fixed: string over-read, fall-throughs, null peers; ENet updated to upstream master, 1 MiB packet and 4 MiB waiting-data limits. Fuzzed (`fuzz_packet`) | `066a224`, `8840592`, `897824d` |
| N2 Server messages | Fixed: token counts checked before indexing | `120381d` |
| N3 Game messages from players | Fixed: bounds-checked parser (`NetMessage`), every index clamped. Fuzzed (`fuzz_message`) | `0b79c47`, `ffbad73`, `8840592` |
| N4 Room descriptions | Fixed: indexing checked, player count clamped, plain text. Rule values that are multiplied later are clamped | `120381d`, `f20b6bc`, `649fc1e` |
| N5 Chat, names, room names | Fixed: plain text everywhere, challenge link escaped, challenge cancel and auto-reject accepted only from the right peer | `68ef9c4`, `f20b6bc`, `dfa8443` |
| N6 MOTD, kick text | Fixed: MOTD sanitized to plain text with https links only | `68ef9c4`, `f20b6bc` |
| N7 Server list | Fixed: HTTPS only, size capped, line format checked | `6a934e2` |
| N8 Updater | Removed. Notify-only GitHub release check instead. Fuzzed (`fuzz_release_json`) | `6a934e2`, `9fec778`, `50869cf` |
| N9 Playlist URLs | Fixed: local files only, 1 MiB playlist cap | `30ce963` |
| F1 Replays | Fixed: heap overflow, sizes, names; parsing split into `ReplayFile.cpp` and validated before anything is applied; 64 MiB total decompressed budget. Fuzzed (`fuzz_replay`) | `4083283`, `649fc1e` |
| F2 animation.xml | Fixed: TinyXML removed; `QXmlStreamReader` loader with size, depth, element and text limits, no DTDs; null, unknown-name and bind-cycle crashes fixed. Fuzzed (`fuzz_animation_xml`) | `d0e543f` |
| F3 Image and sound names in animation.xml | Fixed: relative names only, no `..`, drive letters, colons or control characters; symlinks resolved and kept inside the pack folder | `d0e543f` |
| F4 Images | Fixed: only PNG and JPEG content is decoded, whatever the file name, so other installed image plugins (KDE's XCF, PSD, EXR and others) are never asked; files over 32 MiB and images over 4096 px on a side are refused before decoding (file-parser-findings 10) | `a696349`, `3a15243` |
| F5 Music and sounds | Partly fixed: Vorbis comment overflow, loop recursion, sample rate overflow, stop() race, companion files, empty Ogg pages, repeated floor X values; vgmstream limited to six formats and its RIFF parser fixed. stb_vorbis replaced by libvorbis, with a 64 MiB file cap, chained-format and loop checks; three libvorbis bugs found by fuzzing fixed or avoided (file-parser-findings 18 to 20). Fuzzed (`fuzz_vorbis`) | `8fa991b`, `81b4421`, `393c8bf`, `9e79690`, `83f2d88`, `7a889da`, `6af8637`, `10d3407`, `61ca1b5`, `85315cc` |
| F6 Language JSON | Fixed: no printf formats from translations; parsing limited and exception-free | `cacdcd6`, `b181778` |
| F7 Settings.json | Fixed: exception-free, wrong types fall back to defaults, character ids clamped, folder names must be single plain names. Saved atomically with mode 0600, since it holds the login hash when no keychain works | `b181778`, `368a928`, `7fe22d4`, `98d9f2f` |
| F8 Updater databases | Removed with the updater | `6a934e2` |
| E1 Command line | `--remove-cruft` removed with the updater | `6a934e2` |
| W1 Files written (section 4) | Fixed: every write goes under one data folder (`Client/paths.h`): the per-user folder, created 0700, or the portable folder. Replays, chat logs, playlists and `cache.db` no longer go to the current directory or next to the executable; replay folder names are sanitized and creation errors checked. `Settings.json` is no longer copied from the start folder | `05b0954`, `a43e73e` |
| W2 Import from an older folder | New: copies only regular files under known `User/` folders, never follows symlinks or NTFS junctions (finding 21 in `file-parser-findings.md`), never overwrites, 50,000 files and 8 GiB at most, copies readable by the user only | `3b46a39` |
| E2 DLL and plugin loading (Windows) | Fixed, built and tested by Windows CI: `SetDefaultDllDirectories` first in `main()`, `dinput8.dll` from System32 only, Qt plugins only from next to the executable, per-user install prefix instead of `C:\PuyoVS`, UTF-8 code page manifest | `fd9efdd` |

Ten riskiest locations from section 6: 1 to 8 and 10 are fixed (commits above). 9 (TinyXML) is
fixed in `d0e543f`.

`/security-review` on 2026-12-08 (fresh session, three passes over `origin/master..hardening/phase1`)
found nothing above its 80% bar. Its below-bar notes are fixed: saved login hash bound to its
account (`51eef27`), shared audio device released instead of deleted (`3a43836`), chat room
tooltips escaped (`11d25c6`), network share paths refused in playlists (`d8a2f9c`), and the
reference server's channel cleanup on disconnect (`04eab82`).

Compiler warnings, same day: every target that gets `pvs_harden()` (PuyoVS, Puyolib, Audiolib,
Inputlib, PVS_ENet, tests, and the fuzz harnesses since `f087dbb`) builds with no warnings under GCC and clang at `-Wall
-Wextra -Wformat=2 -Wimplicit-fallthrough`, and the Linux presets now build with `-Werror`
(`PVS_WERROR`, off by default for distro builds). Clearing them found real bugs: two crashes in
stb_vorbis from crafted `.ogg` files (file-parser-findings 14 and 15), an uninitialized return
value in `FShaderGL::setParameter`, a send on the wrong ENet subchannel, an uninitialized
`MusicPlayer` loop mode, a `struct`/`class` mismatch that breaks MSVC linking, leaked random
generators, and broken dead code that was deleted. vgmstream file names are now copied whole or
refused (`0d8c17e`) instead of cut with `strncpy`. Not covered yet: ClientNG, Audiotest and
Inputtest (built without our warning flags; they get a pass before ClientNG ships). MSVC `/W4`
is clean since the Windows CI job (see "Windows CI" below).

Second `/security-review` (fresh session, over the commits above) found nothing above its 80%
bar. Its three notes, traced:
- Piece positions from other players: Field's `p` handler was already safe (`addColorPuyo`
  checks the grid, and so does every Field accessor). MovePuyo's `m` and `q` handlers used them
  raw in sprite arithmetic and a drop loop, which overflowed `int` for extreme values. All three
  now clamp through `net::positionField` (`394486e`). The divider is only used through
  `max(2, m_divider)` and needed no change.
- The rules dialog in MainWindow rendered language-pack text as rich text and leaked the box. One
  shared plain-text dialog now (`142a1f3`).
- The `%lang` folder token skipped the folder-name check. Not reachable (always "EN"); fixed
  anyway (`792a9ef`).
While checking, the last `sprintf`/`strcpy` calls in our code became bounded calls (`319dabf`;
only local data reached them), and the reference server stopped processing a packet up to three
times (`aa32903`).

Third `/security-review` (fresh session, over all of the above) also found nothing above the bar.
Its four notes, traced:
- The MOTD parser opened files. `QTextDocumentFragment::fromHtml` without a resource provider
  loads `<link>` stylesheets, CSS `@import` and background images through `QFile` while parsing,
  so `file://host/share` leaked the NTLM hash on Windows. It now gets a provider that loads
  nothing (`e2c9586`), with a test that fails on the old code. The confidence was only 0.5
  because the reviewer could not check Qt's source; the Qt 5.15 source settles it.
- Chat logs were written under a folder named by the server's channel name, so `../` escaped the
  logs folder when "save chat" was on. The name now goes through `sanitizeFileComponent`
  (`2c7121f`).
- vgmstream's RIFF size checks could overflow where `off_t` is 32 bits (MSVC). They now compare
  by subtraction (`3baced7`). Only Windows was affected, so the new test cases cannot fail on
  Linux.
- A possible null `challenge.game` after `createGame()` is not reachable (network-findings,
  "Needs manual check").

Fourth `/security-review` (fresh session, over everything pushed up to `3cd48d5`) also found
nothing above the bar. Its notes:
- vgmstream's dual-file stereo lookup wrote one byte past a 260-byte stack buffer for a
  259-byte `...left.vag` path (file-parser-findings 17). Fixed in `c74e4b3`, with an ASan test
  that fails on the old code.
- Chat logs were saved as `.html` although they hold plain chat text, so player markup rendered
  in a browser. Now `.txt`, and "save chat" is off by default in both places that read it
  (`14ebe5a`).
- The reference server's sender spoofing (network-findings H1) is unchanged and stays open below.

Fifth `/security-review` (fresh session, over everything up to `0001307`) found nothing above the
bar. Its two low notes are fixed: the keychain build no longer migrates a login hash whose
account is unknown (`31e4fd7`), and the release link may not contain dot segments (`5128c75`).

Decoder replacement, 2026-12-09: the 2007 stb_vorbis copy is gone. `.ogg` files go through
libvorbis and libogg (system libraries on Linux, pinned submodules on Windows and in fuzz builds;
`dd101ea`, `7a889da`, `f4b0db1`). Decoding the 29 bundled sounds with both decoders gave the same
format and length. `fuzz_vorbis` (`6af8637`) found two crashes and a leak inside libvorbis
(file-parser-findings 18 to 20, fixed in `61ca1b5`, `85315cc` and `10d3407`). Two published libvorbis CVEs
(CVE-2026-137079, CVE-2026-137078) are unfixed upstream and not on paths the reader uses.

Qt 6 port, 2026-12-09: the renderer moved from `QGLWidget` to `QOpenGLWidget` (`a696349`) and
the build to Qt 6.4 or newer (`6805ea3`). Pack images now go through one loader with format, file
size and dimension limits (F4). The hidden shared `QGLWidget` is gone, and with it the stale
pointer in memory-findings L2. The client runs on native Wayland, so the XWayland default from
`4d918f3` is removed (`54f8c3c`). Qt 6 finds QtKeychain on most desktops; where the keychain does
not answer, the login hash falls back to `Settings.json` (`2df2040`), which is now written
atomically, readable by the user only (`98d9f2f`).

Portable renderer, 2026-12-13: the client draws every quad through one shader on OpenGL 2.0 or
OpenGL ES 2.0, so the same code can run on phones. The fixed-function calls, the compatibility
profile and the hand-made extension loader (`glextensions.cpp`, `glext.h`) are gone. No new input
reaches the renderer: the two game shaders are compiled into the game, and pack images still go
through the one loader (F4). A shader that does not build logs a warning instead of opening a
dialog, the matrix stack is capped at 64 entries, and `test_render` checks drawn frames against
the old renderer's.

Seventh `/security-review` (fresh session, whole branch up to `348f74f`) found nothing above the
bar. Its two low notes are fixed: a resampler that `Stream::setFormat` could free twice
(memory-findings L9, `7d2ebdd`), and the garbage divisor from a peer's `p` message, which was
already safe at its one use and is now clamped when parsed (`39fe3f1`).

Eighth `/security-review` (fresh session, whole branch up to `dd9d392`) found nothing above the
bar. Three of its notes are fixed: a `PT_CONNECT` after a disconnect crashed the client
(network-findings L5, `c327b83`); a peer's `g|N` garbage count is clamped to the 30 that
`dropGarbage` already capped it at (`b4fd62e`); and the audio device is opened once instead of on
every settings save (`a381853`).

Phase 4 (paths and platform), 2026-12-09:
- One module decides the asset folder (shipped data, read only) and the data folder
  (`Settings.json` and `User/`). A `puyovs.conf` next to the executable still means portable;
  `paths/portable=false` uses the per-user folder with the conf's assets (`05b0954`).
- All writes moved into the data folder, and pack lookups try the user's folder, then the shipped
  data, then the shipped defaults (`a43e73e`).
- Pack files are found whatever their case, without following symlinks out of the pack
  (`ed35f96`).
- A one-time import from an older folder (`3b46a39`).
- Windows DLL search, plugin path and install location (`fd9efdd`), now built and tested by
  Windows CI.
- Linux needed no change: our libraries are static, nothing sets `LD_LIBRARY_PATH`, and
  `check-hardening.sh` already rejects unsafe RPATH entries.

Still open, in order:

1. Legacy server trusts the sender id in packets (network-findings H1). Server-side; closed
   for private rooms, whose server assigns ids (section 8).
2. MOTD dialogs that are never freed (memory-findings R5) and the keychain nested event loop
   (memory-findings L4).
3. Login is still an unsalted MD5 sent in clear to the legacy server. Private rooms carry it
   inside TLS 1.3 (section 8); the login page marks legacy servers as unencrypted.
4. Closed: Windows is built and tested in CI (see below).

### Windows CI

`.github/workflows/ci.yml` builds with MSVC x64 against Qt 6.10.3, with `/W4 /WX` on our targets,
runs all 20 test suites and `tools/check-hardening.ps1` on `PuyoVS.exe`. First fully green run:
48482339060 (ASLR with high-entropy VA, DEP, CFG, `/GS` and CET all reported ok). Bringing it up
found, besides compile errors and warnings:
- the game froze when the 32-bit `timeGetTime()` wrapped after 49.7 days of uptime, and caught
  up stalls without a limit (`07d4a2d`, `ppvs::FrameClock`);
- the import from an older folder followed NTFS junctions out of it (file-parser-findings 21,
  `4d2038f`);
- pack listings and replay loading read UTF-8 paths in the ANSI code page, and a pack folder name
  outside it threw an uncaught exception where the UTF-8 code page manifest is not in effect;
- audio files opened by UTF-8 name failed for non-ASCII paths (`fae5404`);
- `Puyolib` did not link `winmm`, and `Lower()` passed signed chars to `tolower`.

### CodeQL

`.github/workflows/codeql.yml` runs the `security-extended` C/C++ queries on every push. The
first run (48485459633) reported 140 alerts; each has a verdict in `codeql-triage.md`. None was a
vulnerability reachable from the network, a pack or a replay. Seven bounded `int` size products
in Audiolib were moved to `size_t` anyway (`821a0ad`). The vgmstream offset products stay under
"Needs manual check" until the vgmstream update.

### Review of the Windows CI range (`4e08d50..3a7cd61`)

A fresh-context review found nothing at the bar. Notes below it, left for later:
- The import from an older folder checks each entry, then copies it with `QFile::copy`, so
  someone who can write to the old folder could swap a checked file for a symlink in between
  (about 30%, low: the copy lands in the user's own 0700 folder). Hard links pass the check
  but only reach files the user can already read. Empty folders don't count toward the file
  limit.
- The `FolderAssetBundle::list*` functions have no entry limit, and `listPuyoSkins` doesn't
  filter out folders (older than this range; loading still goes through `resolveAssetPath`).
- `test_replay` uses a fixed folder name under the temp directory (test only).

## 8. Private rooms (Phase 5, 2026-12-10)

A room is a server a player runs for friends: `puyovs-server`, or Host room in the game
(`Client/hostroomdialog.cpp`, on `PvsServer/RoomHostThread`). Guest guide: `docs/self-hosting.md`.

```mermaid
flowchart LR
  G[Guest PuyoVS]
  subgraph Host machine
    H[Room: TlsRoomHost + RoomServer<br/>own thread in the game, or puyovs-server]
    K[(data/Server: key 0600, cert)]
  end
  X[Anyone who can reach the port]
  G -- TLS 1.3, certificate pinned by the invite --> H
  X -- TCP connections, handshakes --> H
  K --> H
  H -- relays chat and game messages between members --> G
```

New entry points, all attacker-controlled:

| # | Input | Where | Limits |
|---|---|---|---|
| R1 | TCP connections and TLS handshakes | `PvsServer/TlsRoomHost.cpp` `incoming()` | 64 handshakes, 4 per address (/64 for IPv6), 16 per /24 or /48, random eviction from the busiest network, 10 s deadline |
| R2 | Frames after the handshake | `PvsServer/FrameCodec.cpp` | 4-byte length, at most 64 KiB, bounded buffer; 1 MiB unsent per connection |
| R3 | Room protocol packets | `PvsServer/RoomServer.cpp` | ids assigned by the server, membership checked on every relay, login before anything else, 3 password tries, name and size rules, token bucket, peer and channel caps (network-findings L6 and Stage A notes) |
| R4 | The server's certificate, on the guest side | `PvsServer/TlsClientTransport.cpp` | TLS 1.3 only, no CA store, accepted only when the SHA-256 equals the invite pin and the errors are exactly those of a self-signed certificate |
| R5 | Invites pasted into the server box | `PvsServer/Invite.cpp` | strict parser: scheme, host forms, port, 64 hex pin, 512 characters; inet_aton forms refused |
| R6 | The password file (`puyovs-server`) | `Server/ServerOptions.cpp` | `O_NOFOLLOW`, `fstat`: regular, owned, mode 600; 1 KiB, one line, UTF-8 |

Where a room listens: `PvsServer/NetPolicy.cpp` allows loopback, RFC 1918, 100.64.0.0/10,
fc00::/7 and scoped fe80::/10 only. Host room offers nothing else; `puyovs-server` needs
`--allow-public` for any other address.

Known limits, documented for hosts in `docs/self-hosting.md`:
- The login is the unsalted MD5 the legacy protocol uses, inside TLS; the host can read it.
- 100.64.0.0/10 is also carrier-grade NAT space.
- On Windows the `Server` folder and the password file have no ACL check, and the password file
  is checked by name before it is opened (fresh review of `7e8bd49..67ad0ac`, about 40%).
- 6to4 sources (2002::/16) give one /48 per IPv4 address, so an attacker with several IPv4
  addresses gets several groups (same review, below the bar).
- Encrypted connections that have not logged in are limited by RoomServer's pending-login rules,
  not by the handshake caps.


## 9. Releases (Phase 6 stage 2, 2026-12-11)

What players download, and how they can tell it came from this repository.

Built by `.github/workflows/release.yml` on a `v*` tag (and, without a release, on `ci/**`
pushes). Each build job has `contents: read` only. The `release` job, which runs on tags only,
is the one with `contents: write`, `id-token: write` and `attestations: write`. It refuses a tag
that does not match `project(VERSION)`, collects the files, writes `SHA256SUMS` and the CycloneDX
SBOM, signs a build provenance attestation for every file (Sigstore, keyless, tied to the
workflow run and commit) and creates a **draft** release. A person publishes it.

| Package | What is bundled | What comes from the system | Notes |
|---|---|---|---|
| AppImage (`packaging/appimage/build-appimage.sh`) | Qt 6.12.1 (official build through aqtinstall), the patched libvorbis | glibc 2.39+, OpenSSL 3 (`libssl.so.3`), OpenGL, audio | libssl and libcrypto are removed after deployment and the script fails if one is left, so distribution OpenSSL fixes apply. `check-hardening.sh` runs on both binaries. Assets are found next to the binary (`installedAssetsDir`), which is as trusted as the binary |
| Flatpak (`packaging/flatpak/`) | the game, bundled libvorbis | KDE runtime 6.11 from Flathub (Qt, OpenSSL, SDL2) | Network, IPC, Wayland with X11 fallback, PulseAudio, DRI. No `--filesystem`: a compromised client can only reach its own data folder and files the user picks through the portal. No keychain inside the sandbox, so the login hash uses the 0600 `Settings.json` fallback |
| Windows zip and installer (`packaging/windows/`) | Qt 6.12.1, OpenSSL 3.5.10, the MSVC runtime | Windows | Per-user install under `%LOCALAPPDATA%\Programs`, which other accounts cannot write. OpenSSL's compiled-in OPENSSLDIR, ENGINESDIR and MODULESDIR are under `C:\Program Files`, so `openssl.cnf` and providers cannot be planted by an ordinary user; `build-openssl.ps1` fails if `openssl version -d -e -m` shows anything else. `check-hardening.ps1` runs on every shipped `.exe`. Not Authenticode signed yet, so SmartScreen warns |
| PKGBUILD | ENet (pinned commit) | everything else, from Arch packages | Builds the release tag; `check()` runs the test suites |

Who may start a release: the tag ruleset `release tags` (2026-12-11) lets only a repository
admin create, move or delete `v*` tags, so a token or collaborator with plain write access can't
start a release or move a released tag. The draft is still published by hand.

Relocated assets (`installedAssetsDir`) are used only when `<appDir>/..`, `share`,
`share/puyovs` and `Data` are each owned by root or the user and not writable by group or
others, so a binary unpacked under a shared folder such as `/tmp/x/` can't be fed game data by
another user (fresh review of `a809293..e0daa4d`).

What the attestation proves: the file was built by this repository's release workflow from the
named commit. It does not prove the commit itself is good, and it does not cover the build tools
the workflow downloads; those are pinned by SHA-256 (linuxdeploy, its Qt plugin, appimagetool,
the AppImage runtime, aqtinstall, NASM, OpenSSL) or by digest (container images), see
`dependencies.md`.

Still open for releases:
- Authenticode signing: the policy (`docs/code-signing.md`), the artifact configurations
  (`.signpath/`) and the workflow steps are in place, off: SignPath Foundation declined the first
  application (December 2026), so signing waits for a later one and the repository variables. The signed files come back from outside the job;
  `.github/ci/stage-manifest.ps1` refuses a stage where anything but the two executables changed,
  and CI tests that check on every run. The SignPath token is a secret of the `signing`
  environment, limited to `v*` tags and gated by a required reviewer, and only the two jobs that
  send files to SignPath use it; they run nothing from the build (the smoke test and Inno Setup
  run in `package-signed`, without the token). Each signed file must carry the exact signer
  subject from `SIGNPATH_SIGNER_SUBJECT` and a timestamp (`.github/ci/check-signature.ps1`). The
  release job downloads each artifact by name and checks every file against the SHA-256 its
  job recorded as a job output.
- Still unchecked: whether a job in the same run could delete or replace an artifact between
  upload and download through the artifact API. The checksum check in the release job covers the
  release files; the signing jobs download by artifact ID, and download-artifact fails on a
  mismatch with the digest recorded at upload (its default), which protects the transfer but not
  against a file replaced through the API.
- OpenSSL's compiled-in folders are admin-only when Windows is on `C:`. On a machine where `C:` is
  a second data drive, ordinary users can create `C:\Program Files\OpenSSL` there and plant
  `openssl.cnf` or provider modules. Rare; not handled.
- The Windows zip is only as safe as the folder it is unpacked to (README says where). The
  staged `qt.conf` (`[Paths]`, `Prefix = .`) stops one way in: without it Qt 6 takes the folder
  above the exe as its prefix when `..\lib\Qt6Core.lib` exists there, and loads plugins from
  `..\plugins`, so a zip in `C:\PuyoVS` could load a DLL another user planted under `C:\`
  (CWE-427, found in the release review; `package-windows.ps1` checks both cases in CI).
- The AppImage runtime's `APPIMAGE_EXTRACT_AND_RUN=1` extracts to a predictable folder in `/tmp`
  that another local user could create first. Only used when the player sets that variable.
- The Flatpak runtime is KDE's Qt 6.11 branch, which upstream Qt no longer patches for free; it
  relies on KDE's backports. Move to the 6.12 runtime when Flathub has it.
- The AUR copy of the PKGBUILD gets the tag's checksum from `packaging/arch/make-aur.sh` after
  tagging; publishing it to the AUR is a manual step.
- The Flatpak bundle is not on Flathub, so it gets no automatic updates; the in-game release
  check tells players about a new version.
- ClusterFuzzLite (`.clusterfuzzlite/`) fuzzes pull requests for 10 minutes per sanitizer and
  runs a weekly one-hour batch; its build images use moving `v1` tags (see `dependencies.md`).

## 10. Signed self-updates (2026-12-12)

| Entry | Where | Handling |
|---|---|---|
| N10 `update.json`, `update.json.sig` from the release | `Client/updater.cpp` `fetchSmall` | HTTPS only, 16 KiB and 1 KiB caps, 15 s timeout. The Ed25519 signature is checked first (`Client/updatecheck.cpp` `verifySignature`), then a strict parse (`parseManifest`) and the version rules (`acceptUpdate`). Fuzzed (`fuzz_update_manifest`) |
| N11 The setup or AppImage download | `Client/updater.cpp` `download` | Stopped past the signed size, then size and SHA-256 checked (`verifyFile`). Names come from the signed manifest and must equal the expected name for that version |
| W1 Files written | `.<name>.part` and `<AppImage>.old` next to the AppImage; `<data>/Updates/<setup>` | Only when `installKind` says the running copy is a user-writable AppImage or the per-user Windows install. Nothing elevated |
| X1 Processes started | The new AppImage (restart), the setup with `/SILENT ...` | Only after the checks above; the Windows setup is held with write sharing denied until the game quits |

Design, release steps and what is not covered: `updater-design.md`. Tests: `Tests/test_updater.cpp`,
with each check removed in turn to confirm a test fails.

## 11. Replays of games against the computer (2026-12-12)

Offline games are now recorded when "Save replays" is on, into `<data>/User/Replays/Offline/`.
The file format, loader and limits are the same as for online replays (F1): nothing new is
parsed, and a shared offline replay is as untrusted as any other `.rvs`.

What changed:
- A CPU player's moves are written as the same messages an online opponent sends (`p`, `m`, `q`,
  `g`, `n`, `fo`, `fe`, `fc`, `l`, `s`, `c`), through `Player::recordOfflineMessage`. It only
  records; nothing goes to the network. Each message is length-checked against
  `MessageEvent::message` and dropped if too long.
- On playback those players are ONLINE players, so their messages pass through
  `net::isAcceptablePlayerMessage` and the existing bounded parsers, as for online replays.
- `Player::endPhase` routes an ONLINE player through `WAITGARBAGE`, `CHECKENDFEVERONLINE` and
  `WAITLOSE` under the offline rule sets too. For the online rule sets the result is the same as
  before; the test compares every phase. One side effect: an online room whose rules string is
  unknown falls back to the offline Tsu rules, and there the opponent now waits for the `n`/`g`
  messages instead of dropping garbage on its own, as under the online rules.
- Offline games use the match seed like online games: `m_randomSeedNextList` plus the player
  number (`Player::seedId`), which the replay stores as the online id. The replay rebuilds the
  same queues, and players still get different fever and nuisance patterns.
- File and folder names: an offline player with no online name is written as `CPU <n>` or
  `Player`; names still go through `replayFolderFor` and `sanitizeFileComponent`.

Single-player modes (Endless, Excavation) are still not saved: replays are written when a player
wins. Tests: `Tests/test_offline_replay.cpp` records CPU vs CPU (Tsu, and Fever started near a
full gauge so fever happens), and an idle human vs CPU, plays each file back and compares winner,
score, turns and the final fields. It also checks the phase routing directly, including a player
that tops out when fever ends (found in review: it used to go to IDLE and the replay never ended).
Removing the garbage, fever or lose routing, or the per-player seed, makes it fail.

## 12. Computer-only games and AI levels (2026-12-13)

The offline dialog can make player 1 a computer player, so the computer players play each other,
and sets the level of the computer players (easy, normal, hard). Nothing new comes from the
network or from files apart from two `Settings.json` integers, `offline.playerone` (0 to 3) and
`offline.opponents` (0 to 2), which fall back to the defaults when out of range. The level reaches
the AI through `GameSettings::cpuLevels`, read with a bounds check and clamped by
`aiLevelFromInt`.

With no human player the game starts without character select (each computer player gets a
random character), skips color picking, and starts the next match on its own a few seconds after
each one. Space pauses and Up and Down change the speed, as in replays; rewind stays replay-only.
Each match is saved as an offline replay. Tests: `Tests/test_offline_replay.cpp` plays three
computer-only matches and checks three replays; with `PVS_AI_LEVELS=1` it also plays 20 matches
for each pair of levels and prints the results (hard won 18 to 20 of 20 against normal and easy,
normal 12 to 17 of 20 against easy).

Fixed in review:
- `AI::land` (used by every AI level) left a puyo that started above an edge column at a made-up
  position (0,0), because above the field the outer columns count as walls. Moves into columns 0
  and 5 were judged wrongly, and a group in column 5 could not be popped on purpose. It now starts
  the drop inside the field and refuses a move with no free cell. Test: `checkAiSeesEdgeColumns`.
- A big puyo's color only cycles through the player's colors; the AI now picks only those.
- `getRandom(n)` could return `n` itself (about once in 2^32 calls, since `genrand_real1()` can
  give 1.0); it is now kept below `n`. No test: forcing that exact output would need a 2^32
  seed search. `Player::setCharacter` now uses the sanitized character for its lookups too.
