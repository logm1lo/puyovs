# Memory, lifetime and threading review

Snapshot: `review2` at commit 9fec778. Scope: `Puyolib/`, `Client/`, `Inputlib/`, `Audiolib/` (our glue only: `audiolib.cpp`, `buffer.cpp`, `mixer.cpp`, `stream.cpp`, `resampler.cpp`, `readers/*`; not `minimp3`, `minivorbis`, `speex`, `tinythread`, `fast_mutex`), `PVS_ENet/`. Excluded: `ThirdParty/`, `Puyolib/tinyxml*`, `Puyolib/tinystr*`, `Inputlib/dxsdk/`, `Client/glext.h`.

Network message parsing (`NetMessage.cpp`, `PVS_Packet.cpp` readers, `mainwindow.cpp` / `gamemanager.cpp` split handlers) and file loaders (replay, `animation.xml`, decoders) were not re-audited. A few findings below sit next to those paths; each one says where it overlaps.

Line numbers are for commit 9fec778.

Counts: 0 critical, 0 high, 6 medium, 8 low. Remote: 6. Local only: 8.


## Status on 2026-12-08

Fixed: R1 (`dfa8443`), R2, R3, R4, L3 (`81b4421`), R6 and L5 (`b181778`), L1 (`368a928`), L8
(`6003aeb`, the code is deleted), L9 (`7d2ebdd`). The stream leaks in L6 that come from reader ownership are fixed
in `393c8bf`. The `loopMode` half of L7 is fixed in `341faf6`. L2 went away with the renderer
rewrite on 2026-12-09: there is no shared widget any more, and `GlobalGLDeInit` resets `glMan`
(`a696349`). Open: R5, L4, the rest of L6, the `SDL_OpenAudio` half of L7.

## Findings (remote)

"Remote" here means reachable from another player, the server, or a file people pass around (mod packs, music, language files).

### R1. Dangling `challenge.game` after the game window is deleted on "Room is full"

- Where: `Client/gamemanager.cpp:314` (`delete widget`), `Client/chatroomform.cpp:319, 363, 470, 568` (`delete challenge.game`) and `:395` (`challenge.game->show()`), raw pointer in `Client/chatroomform.h:37`.
- CWE-416 / CWE-415. Severity: medium. Confidence: 80%.
- How it is reached: for a challenge with 3 or more players, `on_ChallengeButton_clicked` creates a hidden game and keeps the raw `GameWidget*`. The game then creates the room `PVSM<ver><nick><id%05i><counter%03i>:<hash>`, and the name is predictable. The public server joins an existing room on create (`PVS_ENet/PVS_Server.cpp:396-410`). If an attacker has already filled that room, `GameManager::channelJoined` runs `delete widget`. When the challenged attacker then sends `reject` or `autoreject`, the client deletes the widget a second time; `accept` calls `show()` on it instead. The result is a double free or use after free on a QMainWindow, triggered by a peer.
- Not verified: the closed production server may refuse to join on create. The dangling pointer is there whatever the server does.
- Fix: hold `QPointer<GameWidget>` in `ChallengeState`, and replace every `delete challenge.game` with `if (challenge.game) challenge.game->close();` (the widget has `WA_DeleteOnClose`). In `channelJoined`, call `widget->close()` or `deleteLater()` instead of `delete widget`.

### R2. Unbounded recursion in `VorbisReader` on crafted loop tags

- Where: `Audiolib/readers/vorbisreader.cpp:63-90` (loop tags read with `atoi`, no range check) and `:110-127` (`read` calls itself).
- CWE-674. Severity: medium (denial of service). Confidence: 85%.
- How it is reached: an `.ogg` voice, sound effect or music file sets `LOOPSTART` past the end of the stream and `LOOPLENGTH > 0`, for example `LOOPSTART=999999999 LOOPLENGTH=1`. When playback reaches the end, `reset()` runs and then `seekForward(loopStart)` leaves `cursor > wantEnd`. The recursive `read` computes a negative `firstLen`, so stb returns 0 samples, and it recurses again without making progress until the SDL audio thread overflows its stack and the process dies. Sound and voice files ship in mod packs (`AssetBundle.h:186-240`), so a shared mod is enough.
- Fix: after reading the tags, require `0 <= loopStart < numSamples`, `loopLen > 0` and `loopStart + loopLen <= numSamples` (compute in `int64_t`), otherwise drop looping. Replace the recursion with a loop that stops when a pass returns 0 frames.

### R3. Resampler buffer size from a file's sample rate: negative or overflowing `new[]`

- Where: `Audiolib/stream.cpp:121-125`, with the rate coming from `vorbisreader.cpp:80` (`sampleRate = info.sample_rate`, unsigned to int).
- CWE-190 / CWE-680. Severity: medium (crash; heap overflow possible with large SDL buffers). Confidence: 80%.
- How it is reached: stb_vorbis rejects only a sample rate of 0 (`minivorbis.cpp:3031`). With a header rate of `0x80000000`, `inSampleRate` becomes `INT_MIN` and `fullLengthIn` becomes about -199 million. `new float[fullLengthIn * inNumChannels]` then throws `std::bad_array_new_length` inside the SDL audio callback, and nothing catches it, so the process calls `std::terminate`. If the device gives larger buffers, `fullLengthIn * inNumChannels` (int) can wrap to a small positive count while the `memset` size on the next line is computed in `size_t`, and that is a heap overflow. vgmstream checks rates (`check_sample_rate`); this path is Vorbis only.
- Fix: in `Stream::Priv::setFormat`, reject a reader whose `sampleRate()` is outside 1000..384000 or whose `numChannels()` is outside 1..16. Compute buffer sizes in `size_t` with an overflow check, and never let an exception leave the audio callback.

### R4. Null dereference in vgmstream glue when a companion file is missing

- Where: `Audiolib/readers/vgmreader.cpp:250` (`new_alib_streamfile(BinaryStream::openUrl(filename))`) and `:185` (`alibStream->url()` with no null check).
- CWE-476. Severity: low. Confidence: 85%.
- How it is reached: the vendored vgmstream opens a second file for several formats: dual-file stereo for mono DSP/VAG/GENH files whose names end in `L`, `R`, `_0`, `left` and so on (`vgmstream.c:346-362, 2953-3011`), plus header/body pairs in many metas. `openUrl` returns `nullptr` when that file is missing, and `new_alib_streamfile` then makes a virtual call through null. Any file in `User/Music/Normal` or `Fever` is picked up automatically (`playlist.cpp` `discover`), so a shared music pack containing `trackL.dsp` without `trackR.dsp` crashes the client when that track plays.
- Fix: in `alib_streamfile_open`, `auto* s = BinaryStream::openUrl(filename); if (!s) return nullptr;`, and have `new_alib_streamfile` return `nullptr` for a null stream.

### R5. Every MOTD message opens a new dialog that is never freed

- Where: `Client/mainwindow.cpp:739` (`new StartupDialog(motd, this)` on every `SUBCHANNEL_SERVERREQ_MOTD`).
- CWE-401 / CWE-770. Severity: low. Confidence: 90%.
- How it is reached: a malicious or compromised server sends MOTD messages in a loop. Each one creates and shows a new top-level dialog parented to the main window, and none is ever deleted (no `WA_DeleteOnClose`), so memory and window handles grow until the client is unusable.
- Fix: keep a single `QPointer<StartupDialog>`. Update its text if it is open, and set `WA_DeleteOnClose` on it.

### R6. Language JSON with unexpected types throws an uncaught `Json::LogicError`

- Where: `Client/language.cpp:86-112` (`isMember` and `operator[]` on values that are not objects, `asString()` in `realName`).
- CWE-248. Severity: low. Confidence: 80% (assumes jsoncpp 1.x with exceptions, the default for the submodule).
- How it is reached: a language file whose root or a section is an array or string makes `isMember` throw. `Translator::translate` runs for every `tr()` call, so a shared translation file crashes the client at startup or when the user picks that language. This overlaps the loader review only at the parse step; the crash is in the lookups.
- Fix: check `isObject()` on the root and on each section before `isMember`, and `isString()` before `asString()`. Alternatively, convert the file once into a `QHash<QString, QString>` at load time.

## Findings (local only)

These need the user's own settings files, environment or UI actions.

### L1. `defaultcharacter` from Settings.json indexes character tables without a bound

- Where: `Client/gamemanager.cpp:180` and `:563` (`PuyoCharacter(settings.integer(...))`, truncated to `unsigned char`), then `Puyolib/Player.cpp:68`, `:142`, `:572` (`m_data->imgCharField[character]`, size 24, followed by a virtual `im->error()` call), `Puyolib/DropPattern.cpp:42` (`dropPattern[p]`, 24 entries), `Puyolib/RuleSet/RuleSet.cpp:338-339` and the same at `:656`, `:853`, `:1045` (`chainBonusNormal[character][n]`), and `Puyolib/CharacterSelect.cpp:499, 654-663` (`findCurrentCharacter` returns -1, then `m_charSprite[-1]` and `m_order[-1]`).
- CWE-129 / CWE-125 (and CWE-843 for the virtual call). Severity: medium. Confidence: 90%.
- How it is reached: set `"account": {"defaultcharacter": 97}` (any value from 24 to 255) in Settings.json, then start any game. Player 1's constructor reads `imgCharField[97]`, which falls past the arrays into `glowShader`, `tunnelShader`, the `Sounds` block and `std::string` internals of `GameData`. It then makes a virtual call through that pointer: a type-confused call or a jump through data, depending on the index. The online code already validates characters (`NetMessage.cpp:291`); this local path was missed.
- Fix: clamp in one place, for example a `PuyoCharacter sanitizeCharacter(int)` returning `ARLE` for `v < 0 || v >= kNumCharacters`, and use it at both `gamemanager.cpp` call sites. Also guard `Player::setFieldImage`, `getFromDropPattern` and `getChainBonus` with the same check, and make `findCurrentCharacter` fall back to 0.

### L2. `GLManager` deletes its shared widget but keeps the pointer

- Where: `Client/glmanager.cpp:13-16` (`delete mGlobalWidget;` with no reset), `:24` (deleted again), used at `Client/gamewidgetgl.cpp:125-126`.
- CWE-416 / CWE-415. Severity: low. Confidence: 90%.
- How it is reached: when the hidden `QGLWidget` has no valid context (broken GL driver, some remote desktop sessions, VMs), the constructor frees it but `globalWidget()` still returns the old pointer. Every `GameWidgetGL` then passes freed memory to `QGLWidget` as `shareWidget`, and `~GLManager` frees it a second time. `GlobalGLDeInit` (`:116`) also leaves `glMan` dangling.
- Fix: `delete mGlobalWidget; mGlobalWidget = nullptr;`, and `delete glMan; glMan = nullptr;`. Better still, hold both in `std::unique_ptr`.

### L3. Audio thread race: `Stream::stop()` clears `reader` with no lock while the mixer reads it

- Where: `Audiolib/stream.cpp:147-152` (main thread writes `reader`, `error` and `observer`), read on the SDL audio thread at `:92-102`, `:279-284`, `:302-309` through `mixer.cpp:85` and `:100-104`. Callers: `Client/musicplayer.cpp:55-57, 111-112, 138-141`.
- CWE-362, plus CWE-401 / CWE-775 for the leak. Severity: medium. Confidence: 85%.
- How it is reached: every track change (start of a match, entering fever, loop-single restart) calls `currentStream.stop()` on the main thread while the mixer may be inside `Priv::read` for that same stream. The audio thread checks `reader`, the main thread sets it to null, and the audio thread then calls `reader->read` or `reader->hasLooped()`, which is a null dereference. `stop()` also never frees the reader, so each stop leaks the decoder state and its open `FILE*`. Over a long session this exhausts file descriptors (1024 by default on Linux), after which sounds and music fail to load.
- Fix: route stop through `Device` under `mixmutex`: remove the stream from `SoftwareMixer::streams`, then reset or delete the reader while holding the lock. Make `paused`, `volume` and `observer` atomics or guard them with the same lock.

### L4. Re-entrancy through the keychain's nested `QEventLoop`: MainWindow can be freed under its own slot

- Where: `Client/credentialstore.cpp:19-27` (`runJob` spins a non-modal `QEventLoop`), called from `Client/mainwindow.cpp:197, 208` (`connectToServer`), `:244` (`closeEvent`) and `:575` (`loginResponse`, itself inside `PVS_Client::receive`).
- CWE-416. Severity: low. Confidence: 80%.
- How it is reached: while the keychain job is pending (a locked KWallet or Secret Service prompt can take as long as the user leaves it), the nested loop still delivers user input. If the user closes the main window, `closeEvent` runs, `WA_DeleteOnClose` posts a deferred delete, and that delete runs inside the nested loop because it was posted at a deeper loop level. `~MainWindow` frees `credentials`, `client` and `ui`. When the loop returns, `CredentialStore::forget` reads `m_settings` from the freed object, and `loginResponse` uses `this` and `ui`. On the `:575` path the stack also returns into a freed `PVS_Client`.
- Fix: do not block on the keychain. Run the job asynchronously and continue from its `finished` signal with a context object, for example `connect(job, &Job::finished, this, [...])`. If a blocking wait must stay, guard it with `QPointer<MainWindow>` and disable the window (`setEnabled(false)`) for the duration.

### L5. Settings.json with unexpected types throws an uncaught `Json::LogicError` at startup

- Where: `Client/settings.cpp:45-58, 82-159` (`isMember` on `settings` or on a section that is not an object; `asString()`, `asBool()`, `asInt64()` on the wrong type).
- CWE-248. Severity: low. Confidence: 85%.
- How it is reached: `"settings": []`, or `"launcher": {"enablemusic": "yes"}`, makes the first `boolean()` or `string()` call throw, and the client aborts on every start until the file is fixed by hand.
- Fix: check `isObject()` before `isMember`, and use `isBool()`, `isIntegral()` and `isString()` before converting, falling back to the default value.

### L6. Resource leaks in the audio and asset glue

- Where: `Audiolib/readers/vgmreader.cpp:33-60` (`stmfile`, `malloc`'d, is never closed; on success the caller's `BinaryStream`, a `FileStream` holding a `FILE*`, is never deleted either). `Puyolib/AssetManager.cpp:30-35, 69-81` (`~AssetManager` and `unloadAll` drop bundles without deleting them; `AssetBundle::active` is always false, so `unloadAll` drops every bundle). `Puyolib/AssetBundle.cpp:105` (`m_translator` never freed). `Client/gamemanager.cpp:306-308` (the "Room is full" `QMessageBox` is never freed).
- CWE-401 / CWE-775. Severity: low. Confidence: 85%.
- How it is reached: each VGM-format sound or track leaks a file handle. Each `createGame` calls `refreshAssetManagerTemplate` and leaks two `FolderAssetBundle` objects, two `GameAssetSettings` and two translators, plus the clones made for the game.
- Fix: `close_streamfile` / `alib_streamfile_close(stmfile)` in `~Priv`, which also deletes the stream. Make `AssetManager` own bundles through `std::unique_ptr` and give `FolderAssetBundle` a destructor that deletes `m_translator`.

### L7. Uninitialized reads

- Where: `Audiolib/audiolib.cpp:59-62` (`obtained` is read after `SDL_OpenAudio` even when that call failed). `Client/musicplayer.cpp:35` and `:151` (`loopMode` is never initialized; `PVSApplication::reloadSettings` sets it only for `normalPlayer`, so `feverPlayer` switches on indeterminate memory).
- CWE-457. Severity: low. Confidence: 85%.
- How it is reached: with no audio device, the mixer is configured from stack garbage (channels 1 to 255) and every `Stream::setFormat` builds a resampler for that channel count. The fever player's end-of-track behavior is undefined.
- Fix: zero-initialize `obtained` and return early when `SDL_OpenAudio` fails. Give `loopMode` a member initializer (`LoopMode::LoopSingle`).
- Also found 2026-12-13 by UBSan in CI (`test_render`): `NextPuyo::NextPuyo` (`Puyolib/NextPuyo.cpp:15`) called `resetPuyoPos()`, which reads `m_orientation` and `m_sign`, before setting them. Only the next-piece positions came out wrong. Fixed with member initializers and the call moved after them; `test_nextpuyo` builds a `NextPuyo` over non-zero memory and fails under UBSan without the fix.

### L8. `BinaryStream::readAll(int*)` writes through a stale pointer after `realloc`

- Where: `Audiolib/buffer.cpp:208-224`.
- CWE-416 / CWE-787. Severity: low. Confidence: 95% that the code is wrong, but it has no callers today (`FileStream` overrides it and nothing calls `readAll` on a `MemoryStream`).
- What happens: `bufferptr` keeps pointing into the block that `realloc` freed, the next `read` writes 1024 bytes into freed memory, and `*len` is set to the size of the last chunk instead of the total. `FileStream::readAll` (`:299-307`) also skips the `ftell == -1` and `malloc` null checks.
- Fix: delete both `readAll(int*)` overloads and the `Buffer readAll()` wrappers, or rewrite them on `std::vector<char>` with an offset instead of a pointer.

### L9. `Stream::setFormat` can leave a freed resampler behind

- Where: `Audiolib/stream.cpp:117` (as of `348f74f`), freed again in `stop()` (`:191`) and `~Priv` (`:42`).
- CWE-415. Severity: low. Confidence: 95% that the code is wrong; no path in the game reaches it.
- What happens: `setFormat` deletes the resampler and only creates a new one when the format needs conversion. A second call that needs none leaves the pointer dangling, and the next `stop()` or the destructor frees it again. The mixer always passes the fixed device format, so every call on a stream decides the same way. Found as a below-bar note by the seventh `/security-review`.
- Fixed in `7d2ebdd`: the resampler is a `std::unique_ptr`. `test_audio_stream` fails on the parent commit (ASan heap-use-after-free; glibc abort in the hardened build).

### L10. Closing a game window logs through the game's freed debug log

- Where: `Puyolib/AssetManager.cpp:33` (as of `64d4ab1`), reached from `GameWidgetGL::~GameWidgetGL` (`Client/gamewidgetgl.cpp`), which deletes the game and then the asset manager.
- CWE-416. Severity: low. Confidence: 95%; ASan reports it every time a game is closed in the same order as the client.
- What happens: `Game::~Game` deletes the `DebugLog` it was given, but the asset manager still holds it (from `activate`) and its destructor calls `log` on the freed object, reading a `std::function` from freed memory. Nothing outside the client's own objects controls it, so it is a crash or heap corruption risk, not something a peer can steer.
- Fixed: the game calls `AssetManager::deactivate()` before deleting them, which makes the manager and its bundles forget the frontend and the log. Loads after that return nothing instead of reaching the freed frontend, and the manager logs only while it has a log. `test_offline_replay` (`checkAssetManagerOutlivesGame`) fails without the fix under ASan. Found by the new `test_render` in the ASan build.

## Needs manual check

1. `Audiolib/mixer.cpp:76-83`: `scratchBuffer` holds 64K floats, and `read()` never clamps `bufferFrames * channels` to it; `maxFrames` is computed but never used. `SDL_OpenAudio` with a non-null `obtained` allows any change, so a device that negotiates 8 channels and 16384 frames would overflow the heap on the audio thread. Check which buffer sizes SDL actually grants on PipeWire, WASAPI and CoreAudio. Fix either way: `bufferFrames = std::min(bufferFrames, maxFrames)`.
2. `Audiolib/audiolib.cpp:37-46, 66-76`: the callback returns while still holding `mixmutex` once `quitsignal` is set, and `~Device` holds the lock across `SDL_CloseAudio`, which joins the audio thread. If the thread is about to enter the callback, shutdown hangs. Separately, `GameAudio::~GameAudio` (`Client/gameaudio.cpp:14`) deletes the process-wide `alib::device`, and `alib::close()` never resets it, so any later `alib::open()` returns freed memory. Today this only happens during `~MainWindow` at exit; check that nothing calls `setMusicMode` or `reloadSettings` afterwards.
3. Exit ordering: `~MainWindow` deletes `gameManager` (which closes games through `deleteLater`) and then `client`. If those deferred deletes ever run afterwards, `~GameWidgetGL` (`gamewidgetgl.cpp:143-148`) calls `leaveChannel` on the freed `PVS_Client`. With the current `main.cpp` they probably never run; confirm.
4. `Puyolib/MovePuyo.cpp:1131`: `sprintf` of 17 `%i` into `char[100]` (worst case 206 bytes). All values are local game state, and I could not get past about 70 bytes with realistic values. `MovePuyo.cpp:443`, `Field.cpp:712` (worst case 194 of 200), `Field.cpp:1520` and `Game.cpp:1028` (char[1000]) fit. Convert them to `snprintf` or `std::string` anyway.
5. Modal `QMessageBox::exec()` inside the render path (`fshadergl.cpp:104, 114, 132`, `glmanager.cpp:100`) runs a nested event loop while `GameManager::process` is iterating games. A `deleteLater` that runs inside it would free the `GameWidgetGL` whose `process()` is still on the stack. The shader sources are built in, so this only fires on driver errors.
6. `Client/gamemanager.cpp:148`: the `DebugLog` handler captures the `GameManager` `this` and lives in each `Game`, which can outlive the manager. `~DebugLog` (`DebugLog.cpp:8-12`) calls it. The handler touches no members today, so it is benign; it would break as soon as it uses one.
7. `Client/netclient.cpp:150` (`NetClient::id`): `getPeerInChannel(...)->id` with no null check. The only caller, `gamemanager.cpp:591`, passes a name that `PVS_Client` has just resolved, so it is safe today.
8. `Puyolib/Field.cpp:353-360` (`Field::get`): `isEmpty` returns false outside the field, so `get` indexes `m_fieldPuyoArray` out of bounds for x < 0, y < 0, or the outer columns above the field. No callers today.
9. `PVS_ENet/PVS_Client.cpp:222` with `:592-600`: `disconnect()` passes `globalChannelList.back()->name.c_str()` to `leaveChannel`, which destroys that channel and its name first. It is safe only because `send == false` returns before the pointer is used again.
10. `Client/settingsdialog.cpp:305`: busy-wait on a non-atomic `is_initialized()` flag. It is single-threaded today, so the loop is either skipped or spins forever.
11. Data races that are formally undefined but benign today: `Stream::setVolume`, `identifyAsMusic`, `pause` and `resume`, and `MusicStreamObserver` reads, all main thread against audio thread without the lock (`stream.cpp:155-163, 361-367`).

## Patterns to ban

Grep checks for CI over `Puyolib Client Inputlib Audiolib PVS_ENet`, excluding `tinyxml*`, `tinystr*`, `dxsdk`, `minimp3*`, `minivorbis*`, `speex`, `tinythread*`, `fast_mutex.h` and `glext.h`:

```
\b(strcpy|strcat|sprintf|vsprintf|gets|strtok|atoi|atol|atof)\s*\(
\bsscanf\s*\([^;]*%(s|\[)
\bsscanf\s*\(                               # warn: use std::from_chars / net::parseInt
\bnew\s+[A-Za-z_:<>]+\s*\[                   # raw new[]: use std::vector
\b(malloc|calloc|realloc|free)\s*\(          # in .cpp files
\bdelete\s+(widget|challenge\.game|w|tab)\b  # QWidget deletes: use close()/deleteLater()
\bQEventLoop\b                               # nested loops: re-entrancy (allow-list credentialstore until fixed)
\.exec\(\)                                    # modal exec outside top-level UI handlers needs review
\bassert\s*\(                                # not validation; use explicit checks
\(\s*[A-Za-z_:]+\s*\*\s*\)\s*[A-Za-z_(&]     # C-style pointer cast: use static_cast/reinterpret_cast
\bGameWidget\s*\*\s*game\s*;                 # raw GameWidget* members: use QPointer<GameWidget>
```

Also turn on `-Wconversion -Wsign-conversion` for `Audiolib/stream.cpp` and `Audiolib/mixer.cpp`, and `-fsanitize=address,undefined` with `-fsanitize=thread` in one CI job that plays a sound file.

## Self-review

Changes after a second pass:

- Removed `Game.cpp:1196` `strcpy` (bounded by `substr(0, 31)` into `char[32]`) and `Field.cpp:728` `strcpy` (guarded by `length() < 64`): both safe.
- Removed `packetWriter` `memcpy` (bounded when `dynSize`) and the `Player.cpp:2407` `memcpy` (length checked).
- Moved the mixer scratch-buffer overflow and the Device teardown deadlock to "Needs manual check": the code is wrong, but I could not show the triggering condition.
- R1 stays a finding but rests on the room join semantics of the public `PVS_Server`; the production server is closed.
- R3 confidence stays at 80%: the negative `new[]` path is certain with GCC, Clang and MSVC, but I did not build a sample file.
- L8 stays in "local only" even though it is dead code, so that someone deletes it; it is not reachable today.

Not verified:

- Nothing was compiled or run. No sanitizer builds, no crafted `.ogg`, `.dsp` or Settings.json was tested.
- The jsoncpp version that actually gets built (system package or submodule; the submodule checkout was empty) and whether it throws or asserts on type errors.
- The SDL2 version, and the buffer sizes it negotiates with `SDL_OpenAudio(&desired, &obtained)`.
- Closed-server behavior for create-on-existing-room (R1).
- `Puyolib/Animation.cpp`, `AI.cpp`, `OtherObjects.cpp`, `Sprite.cpp`, `Menu.cpp`, `Puyo.cpp` and most of `Player.cpp` and `MovePuyo.cpp` got only grep-level review (indexes and allocations), not a full read.
- `PVS_ENet/PVS_Server.cpp` beyond the channel-create path; the server is not part of the shipped client.
- `Inputlib/drivers/dinputdriver.cpp` on Windows (bounds look right; `LoadLibraryW` search order is in the attack-surface doc already).
- Qt behavior for deferred deletes inside nested `QEventLoop`s (L4) is from my reading of Qt 5 `QCoreApplication::sendPostedEvents`, not from a test.
