# Network parsing audit: PuyoVS client snapshot 4083283

Scope: fixes in 0b79c47..4083283 (Part A) and the remaining network-facing code in `PVS_ENet/`,
`ThirdParty/enet/`, `Client/` and `Puyolib/` (Part B). Line numbers refer to 4083283.

How this was checked: source reading with data flow traced from `PVS_Client::receive()` through
`NetClient` signals to the Qt/Puyolib handlers. I also built `Tests/test_netmessage.cpp` and
`Tests/test_packet.cpp` (with the vendored ENet) using g++ and `-fsanitize=address,undefined`.
Both pass. Nothing was built with MSVC and no live server was used.

Severity counts (section "Findings"): critical 0, high 1, medium 2, low 4.

## Review of existing fixes

- `Puyolib/NetMessage.cpp:165-169`: `marginTimer`, `normalGQ` and `feverGQ` from a spectate update
  are passed through unclamped. `Player::updateTray()` then computes `gq + cq`
  (`Puyolib/Player.cpp:826-838`), which is signed overflow (UB) for `gq` near INT_MAX. Garbage
  arithmetic in `Field::dropGarbage()` has the same problem. Fix: clamp both GQ values to
  `[0, 100000]` and `marginTimer` to `[0, 60*60*60]` in `parseSpectate()`.
- `Puyolib/NetMessage.h:26`: the comment says `FeverCounter::m_sprite` has 8 entries. It has 7
  (`Puyolib/FeverCounter.h:52`). A count of 7 is only safe because `Player::addFeverCount()`
  returns early at 7 (`Player.cpp:1320`) before `FeverCounter::getPos()` indexes
  `m_sprite[m_realCount]` (`FeverCounter.cpp:131`). Fix: correct the comment and make `getPos()`
  use `min(m_realCount, 6)` so the safety does not depend on the caller.
- `Puyolib/NetMessage.cpp:166-171`: chain values are clamped to `[0, 99]`, but 0 is still accepted.
  `getVoicePattern()` in the non-fever path does `--chain` and then `voicePatternClassic[min(chain, 6)]`
  (`Puyolib/DropPattern.cpp:645, 666-667`), which reads index -1 if it is ever called with
  `m_chain == 0`. The added `max(0, ...)` at `Player.cpp:1255` shows the author expected chain 0
  in `destroyPuyos()`. Whether `garbagePhase()` can then call `prepareVoice(0, ...)` after a
  spectate update depends on `m_destroyPuyosTimer`; I did not prove it. Fix: `chain = max(0, min(chain, 6))`
  in `getVoicePattern()`.
- `PVS_ENet/PVS_Client.cpp:80`: `requestConnect()` writes the result of `enet_host_connect()`
  straight into `serverPeer`. When the single peer slot is busy (for example an existing or
  half-open connection), `serverPeer` becomes NULL while `connected` may still be true. Later
  `sendPacket()` and `requestDisconnect()` pass NULL to `enet_peer_send()` /
  `enet_peer_disconnect()`. Fix: assign to a local and only store it on success.
- `PVS_ENet/PVS_Client.cpp:221-224`: the fix touched `disconnect()` but left the `break` inside
  `while (!globalChannelList.empty())`, so only one channel is torn down. See finding L1.
- `PVS_ENet/PVS_Packet.cpp:307-323`: `getChars()` was not converted to the new `readRaw()` style.
  `ppos + n > packet->dataLength` wraps on 32-bit builds (`size_t` is 32 bits on Win32), which
  turns the bound check off. It has no callers today. Fix: `if (ppos > len || n > len - ppos) return nullptr;`
  or delete it.
- `PVS_ENet/PVS_Packet.h:96-99` (MSVC): the byte swap uses a runtime `if (sizeof(in) == 2)`, so for
  `T = unsigned int` the compiler still instantiates `pvs_htons(in)` with an `unsigned int`
  argument. MSVC reports C4244 (possible loss of data) at /W3 or /W4 for that line in every
  4-byte instantiation, which breaks the warning-clean rule in CLAUDE.md. GCC and Clang are
  silent without `-Wconversion`. Fix: `if constexpr (sizeof(T) == 2) ... else if constexpr (sizeof(T) == 4) ...`.
  The same pattern is in `packetWriter::writeValue()` (`PVS_Packet.h:52-55`). I did not compile
  with MSVC, so the exact warning level is unconfirmed.
- `PVS_ENet/PVS_Client.cpp:297-299`: `if (currentPVS_Peer == nullptr) return;` sits inside
  `if ((currentPVS_Peer = ...))` and can never fire. Harmless; remove it to avoid suggesting a
  check that does not exist.
- `Client/startupdialog.cpp:17`: the MOTD is HTML-escaped before the URL regex runs, so a URL with a
  query string (`?a=1&b=2`) is cut at the escaped `&amp;` and the link goes to a truncated
  address. All MOTD formatting is also lost (probably intended). Fix: find URLs in the plain text
  first, then escape the text segments and the URL separately.
- Wire compatibility (`Puyolib/NetMessage.cpp:40-74`, `:213-242`): checked every sender in this tree
  against the new parser. `p|` (16 ints, `Field.cpp:711`), `m|` (17 ints, `MovePuyo.cpp:1128`),
  `q|` (4, `MovePuyo.cpp:441`), `g|` (1, `Field.cpp:1520`), `s|`/`c|`, `d o n l fo fe fc exit`,
  and `spectate|` (`Game.cpp:1048-1073`) all pass, and the positional mapping is unchanged. Two
  differences remain versus the old `sscanf("%i")`: octal and hex numbers are now rejected, and a
  message with one bad field is dropped entirely instead of being half-parsed. Current senders
  use `sprintf("%i")`/`toString()`, so this is fine for this build. The old commented-out `m|`
  format in `MovePuyo.cpp` used `%f` for the three counters; if any deployed client (b31 or
  older) still sends floats there, every `m|` from it is now dropped. Fix: confirm against a
  capture from the oldest supported client, or accept `-?[0-9]+(\.[0-9]*)?` for fields 12 to 14.
- `Puyolib/NetMessage.cpp:134-139` (informational): the kept mapping means the receiver stores the
  sender's `predictedChain` in `m_feverGarbage.gq` and the sender's `allClear` in
  `m_predictedChain`, and always sets `allClear = 0`. This is the pre-existing behaviour and is
  kept on purpose. Worth a comment in `Game::sendUpdate()` so nobody "fixes" one side only.
- `Puyolib/Field.cpp:726-729`: `Player::addMessage()` moved from `strcpy` to `memcpy`, but the
  identical replay-recording code here still uses `strcpy`. The data is local (own placement), so
  this is a consistency issue, not a bug.
- No problems found in: `splitFields()`, `parseInt()` limits (11 chars, `[INT32_MIN, UINT32_MAX]`),
  `parseSpiceSelect()` (0..4 matches `m_spice[5]`), `parseCharacter()` (0..23 matches
  `kNumCharacters`), `isFieldString()` (indexes are bounds-checked in `addColorPuyo()` anyway),
  the `isEmpty()` change (old code read past `new Puyo*[gridY]` for outer columns, new code returns
  "wall"; no gameplay change that I can see for in-bounds positions), `packetReader::getString()`
  and `readRaw()`, the Npeers cap, the PT_NAME and leave-peer null checks, the added `break`s,
  `mainwindow.cpp` description and ranked-count checks, `chatroomform.cpp:252`, and the replay
  NUL termination at `Game.cpp:1424-1426`.

## Findings

### H1. Reference server trusts the sender id written in the packet
- Location: `PVS_ENet/PVS_Server.cpp:163-200` (PT_MESCHANNEL), `:202-240` (PT_MESCHANNELPEER),
  `:241-323` (raw variants), `:147-161` (PT_MESSERVER uses `getPVS_PeerFromID(id)`).
  Related: `:565-600` PT_CHANGEDESCRIPTION has no membership check at all.
- CWE-290 (authentication bypass by spoofing), CWE-862 for the description handler.
- Severity: high (for any deployment of this server code; the production server is closed, so
  whether it has the same flaw is unknown).
- Exploit: any connected client sends PT_MESCHANNEL with `id` set to another member of a game
  room; the server only checks that this id is in the channel (`:181`) and relays the packet with
  that id, so every client attributes it to the victim. The attacker does not need to be in the
  room, which makes every Puyolib game-message handler, the "l" (lose) message, chat and the
  challenge messages (`autoreject`, `cancel`) reachable by any user on the server.
- Confidence: 90% (code traced; impact on clients traced through `PVS_Client.cpp:270-279` and
  `GameManager::channelMessageReceived`).
- Fix: in every handler derive the sender from `getPVS_Peer(event.peer)` and drop the packet when
  the id field differs. In PT_CHANGEDESCRIPTION require that the sender is in the channel.

### M1. Dangling `challenge.game` after "Room is full" deletes the game widget (double free)
- Location: `Client/gamemanager.cpp:313` (`delete widget`) versus `Client/chatroomform.cpp:529-532`
  (stores raw pointer), then `:318`, `:362`, `:567` (`delete challenge.game`) and `:388-399`
  (`challenge.game->show()`).
- CWE-415 / CWE-416.
- Severity: medium.
- Exploit: when the victim starts a challenge for 3 or more players, a hidden game is created
  and joins a room whose name is predictable (`matchRoomPrefix + nick + "%05i%03i"(id, counter) + ":"`,
  `chatroomform.cpp:516-518`); if the attacker has already created that room with at least
  `numPlayers` connections, `GameManager::channelJoined()` sees the room as full and deletes the
  widget, but `challenge.game` still points at it. Any peer then sends `autoreject` on
  CHANNEL_CHALLENGE (accepted from anyone, `chatroomform.cpp:310-321`), or the victim presses
  Cancel, and the freed `GameWidgetGL` is deleted again through its vtable.
- Confidence: 80% (the free and the second delete are traced; the precondition needs several
  attacker accounts or a malicious server).
- Fix: hold the widget in a `QPointer<GameWidget>` in `ChallengeState`, and in
  `channelJoined()` use `widget->close()`/`deleteLater()` instead of `delete`. Also only accept
  `autoreject`/`cancel` from `challenge.challengedUser`/`challenge.challenger`.

### M2. ENet allocates up to 1 GiB per fragmented packet and aborts on failure
- Location: `ThirdParty/enet/enet/protocol.c:557-561, 597` and `:676-680, 721`;
  `callbacks.c` (`enet_malloc` calls `abort()` when malloc fails).
- CWE-770 / CWE-400. Same failure mode as CVE-2006-1195.
- Severity: medium.
- Exploit: the server (or anyone who can inject into the session, see "Needs manual check") sends
  SEND_FRAGMENT commands with `totalLength` near 1 GiB and different `startSequenceNumber`s; each
  first fragment allocates the whole buffer before any data arrives. On Windows (commit charge) or
  any 32-bit build the allocation fails quickly and `enet_malloc()` calls `abort()`, killing the
  client; on 64-bit Linux it depends on overcommit.
- Confidence: 80%.
- Fix: update ENet (1.3.12+ adds `host->maximumPacketSize`, default 32 MiB, and
  `maximumWaitingData`), then set `host->maximumPacketSize` to something like 64 KiB in
  `PVS_Client::initNetwork()`. Also install `enet_initialize_with_callbacks()` with a
  `no_memory` handler that does not abort.

### L1. `PVS_Client::disconnect()` tears down only one channel
- Location: `PVS_ENet/PVS_Client.cpp:221-224`.
- CWE-672 (operation on a resource after expiration).
- Severity: low.
- Exploit: after a disconnect while in several channels (lobby plus game rooms), the other
  `PVS_Channel` objects and their `PVS_Peer`s survive into the next session. Messages for those
  stale channel names are accepted with peers from the old session, and re-joining the same room
  fails with "Attempting to join a channel you're already connected to" (`:398-404`).
- Confidence: 90%.
- Fix: remove the `break`, so the loop destroys every channel.

### L2. Room and chat room descriptions rendered as rich text
- Location: `Client/mainwindow.cpp:761` (`ChatroomDescriptionLabel`), `:968` (`FriendlyMatchScore`,
  from `currentscore:` in the room description, `:286-287`), tool tips at `:658`, `:691`;
  `Client/searchdialog.cpp:42` (`QTextEdit::setText` on server search results).
- CWE-116 / CWE-79 (rich text injection in Qt widgets).
- Severity: low.
- Exploit: any user creates a chat room or sends PT_CHANGEDESCRIPTION for an unlocked room (no
  membership check, see H1) with HTML such as `currentscore:<h1>...</h1><a href=...>`; `QLabel`
  uses `Qt::AutoText`, so every lobby user who selects the room sees attacker-controlled markup
  (spoofed text, links, local images). Links are not opened automatically (no `openExternalLinks`).
- Confidence: 85%.
- Fix: `setTextFormat(Qt::PlainText)` on both labels, `setPlainText()` in the search dialog, and
  `toHtmlEscaped()` for the tool tip strings.

### L3. Client accepts an unsolicited inbound ENet connection after a server-side disconnect
- Location: `PVS_ENet/PVS_Client.cpp:204-211` (`connect()` adopts any CONNECT event),
  `Client/netclient.cpp:344` (polling continues while `mTryConnectFlag`), `Client/mainwindow.cpp:429`
  (`logOut()` only calls `disconnectFromHost()` when still connected, so the flag stays true),
  `Client/mainwindow.cpp:419-423` (`logIn()` sends `username|passwordhash`).
- CWE-940 (improper verification of source of a communication channel), CWE-522.
- Severity: low (downgraded in self-review: needs the client's IP and ephemeral UDP port and
  inbound reachability; an on-path attacker can already read the plaintext login).
- Exploit: after the server drops the client, the ENet host keeps being serviced with its only peer
  slot free, so a CONNECT from any address is accepted and becomes `serverPeer`. The attacker then
  sends PT_CONNECT, `onConnect()` fires `MainWindow::connected()`, and the client sends the user
  name and the stored MD5 password hash (usable as the login credential) to the attacker.
- Confidence: 80% for the code path; reachability not tested.
- Fix: in `connect()`, reject any `event.peer` that is not the peer returned by
  `enet_host_connect()`; clear `mTryConnectFlag` in `NetClient::onDisconnect()`; consider an
  `intercept` callback that drops datagrams not from the server address.

### L4. ENet accepts zero-length fragments and delivers uninitialised heap memory
- Location: `ThirdParty/enet/enet/protocol.c:533-538, 557-561, 597, 602-615` (reliable) and
  `:650-655, 676-680` (unreliable); `packet.c` (`enet_packet_create(NULL, n)` does not zero).
- CWE-908 (use of uninitialised resource).
- Severity: low.
- Exploit: the server sends `fragmentCount` SEND_FRAGMENT commands, each with `dataLength == 0`;
  every fragment marks its bit and decrements `fragmentsRemaining` without copying data, so a
  packet of `totalLength` uninitialised heap bytes is dispatched to `PVS_Client::receive()` and
  parsed as a PT_* message. The data stays inside the client unless a handler reflects it (for
  example PT_NAME sets the user name, which is later sent in challenge room names).
- Confidence: 80%.
- Fix: upstream d7e5470 (reliable) and 657eaf9 (unreliable) add `fragmentLength <= 0` and
  `totalLength < fragmentCount` checks; backport or update.

### L5. PT_CONNECT after a disconnect writes through a null peer

- Location: `PVS_ENet/PVS_Client.cpp:248` (as of `dd9d392`)
- CWE: CWE-476
- Severity: Low (client crash, server only)
- Confidence: 95%
- Scenario: `disconnect()` deletes the peer data and clears `serverPeer->data`, so `getPVS_Peer()` returns null. A server that sends `PT_CONNECT` again at that point, or before any connection, makes the client write the id through the null pointer and crash.
- Status: fixed in `c327b83`; `test_pvs_client` segfaults on the parent commit. Found as a below-bar note by the eighth `/security-review`.

### L6. Room host: half-open TLS handshakes could fill every slot (fixed)

- **Where:** `PvsServer/TlsRoomHost.cpp`, `incoming()`, before the fix.
- **CWE:** CWE-400, CWE-770. **Severity:** medium with `--allow-public`, low otherwise (LAN or
  VPN peers only). **Confidence:** 85%. Found by the Stage B fresh-context review.
- **Scenario:** an attacker opens TCP connections and never sends a ClientHello, 4 from each of 16
  IPv6 /64s (one home /56 has them), filling all 64 handshake slots. New connections were refused
  until the 10 s timeout, and reconnecting kept every real guest out.
- **Fix:** handshakes are also capped per network group (IPv4 /24, IPv6 /48; 16 by default), and
  when all slots are taken a newcomer from a quieter group replaces a random handshake from the
  busiest group, as RoomServer does for pending logins. `test_tls_host` fills the slots from
  127.0.0.0/24 and joins from 127.0.1.1; it fails on the old code.

## Needs manual check

- Resolved 2026-12-08 (second `/security-review` note): positions and divider in `p`, `m` and `q`
  messages. Traced: the divider is only used as `max(2, m_divider)` (`Player.cpp:1267`); Field
  indexes only after bounds checks. MovePuyo used `m`/`q` positions raw in sprite arithmetic and
  the `q` drop loop (signed overflow, no memory access). Clamped to [-256, 256] in `394486e`.
- Resolved 2026-12-08 (third `/security-review` notes):
  - MOTD resource loads, CWE-918/CWE-200. `Client/richtext.cpp` passed the server's HTML to
    `QTextDocumentFragment::fromHtml` with no resource provider. In Qt 5.15 the importer then
    uses the fragment's own document, whose `loadResource()` opens `file:` URLs with `QFile` for
    `<link type="text/css">`, CSS `@import` and `background` attributes. On Windows a
    `file://host/share` URL connects over SMB and sends the NTLM hash; on Linux `/dev/zero` is
    read until memory runs out. The MOTD crosses unencrypted ENet, so a network attacker can
    send one too. Fixed in `e2c9586`: the parser gets a document that loads nothing. The FIFO
    test in `test_richtext` fails on the old code for all four forms.
  - Chat log path, CWE-22. `ChatroomForm`'s destructor wrote `User/Logs/<channel>/<date>.html`
    with the server's channel name as it came, so `../` wrote chat text outside the game folder
    when "save chat" was on. Fixed in `2c7121f` through `sanitizeFileComponent`. "Save chat" was
    not really off by default: `ChatroomForm` read a missing setting as off, but the Settings
    dialog showed it ticked, so the first OK in Settings turned it on. Both default to off since
    `14ebe5a`.
  - `Client/chatroomform.cpp:258-260` shows `challenge.game` right after `createGame()` without
    a null check. Not reachable: `createGame()` always returns a new widget, and the room-full
    `delete widget` (`gamemanager.cpp:314`) runs later from a network status message. The
    `QPointer` from the M1 fix covers the deferred uses, which check it. No change.
- Resolved 2026-12-08 (fourth `/security-review` note): chat logs held the plain text of the chat
  but were saved as `.html`, so player-typed markup, `<script>` included, rendered when a log was
  opened in a browser (CWE-79, low). Saved as `.txt` since `14ebe5a`.
- Resolved 2026-12-08 (fifth `/security-review` notes, both low):
  - The keychain build migrated an old Settings.json login hash under account/server and
    account/name, which follow the login boxes and can name another server than the one the hash
    was saved for (CWE-522). Since `31e4fd7` both builds use only the recorded `password_for`
    account and drop the hash otherwise.
  - The release check accepted `/<repo>/releases/../../other/repo` as a release page of our repo;
    a browser opens it as the other repo (CWE-601, needs a bad response from GitHub's API).
    Dot segments and backslashes in the decoded path are refused since `5128c75`.

- `Client/gamemanager.cpp:530-532` and `Puyolib/Player.cpp:2496-2560`: `spectate|` is applied at any
  time from any bound player, with no game-state check. It resets RNG, both fields and the phase
  of that player's object mid-match (`clearField()` deletes puyos). I found no dangling pointer
  (`predictChain()` copies are synchronous), but phase/field combinations such as GARBAGE with
  chain 0 are not proven safe (see the `getVoicePattern()` note above). Suggest: only accept
  `spectate` while we are spectating or the sender just joined.
- Modal `QMessageBox::exec()` inside network callbacks (`Client/mainwindow.cpp:559-592, 716, 778`):
  runs a nested event loop while `PVS_Client::receive()` is on the stack. The game loop
  (`GameManager::exec`) and ENet servicing stop until the dialog closes, so the server can time
  the client out. Re-entrancy via user actions (log out, close a game) during the nested loop did
  not lead to a use-after-free in the paths I traced, but I did not check every slot.
- `PVS_ENet/PVS_Client.cpp:441-447`: PT_PEERJOINCHANNEL "join" registers the new peer with the stale
  `currentStatus` from an earlier PT_CHANGESTATUS instead of reading the status byte that the
  protocol description says follows the name. Player/spectator counts in `channelJoined()` and
  the chat user list may be wrong. Needs a packet capture of the real server to confirm the
  status byte is present.
- `PVS_ENet/PVS_Client.cpp:307-366`: PT_RAWMESCHANNEL(PEER) reads `length` without checking it
  against the remaining bytes and stores `event.packet` in `currentPacket`, which dangles after
  `enet_packet_destroy()` in `checkEvent()`. Nothing is connected to `rawChannelMessageReceived`
  today, so it is latent. Fix before anyone uses it.
- `Client/netclient.cpp:145`: `NetClient::id(channel, peer)` dereferences `getPeerInChannel()`
  without a null check. The only caller (`gamemanager.cpp:599`) passes a name that was just
  resolved, so not reachable today.
- Rich text in L2: on Windows, an `<img src="file://host/share/x.png">` in a `QLabel` may make Qt
  open a UNC path (SMB, NTLM hash leak). Not tested.
- `Client/chatroomform.cpp:306-321`: `cancel` and `autoreject` are accepted from any peer, not only
  the challenge counterpart. With H1 even non-members can send them. State tampering only
  unless combined with M1.
- `Client/mainwindow.cpp:719-725`: every MOTD message opens a new `StartupDialog`; a server can spam
  dialogs. Low impact.
- ENet session injection: the vendored ENet has no authentication; an off-path attacker who knows
  the client IP and port, spoofs the server address, guesses the 2-bit session id and hits the
  reliable window can inject commands. That is what would make M2 and L4 reachable without a
  malicious server. Not tested.
- `Puyolib/Player.cpp:2425`: queue cap of 1024 messages drops silently and permanently desyncs
  that player with no disconnect. Probably never hit by honest clients; not measured.
- Older client compatibility (b31): no capture available, see the `m|` note in the review section.

## ENet upstream delta

Vendored copy: `ThirdParty/enet/enet`. The header says 1.3.6 (`include/enet/enet.h:26-28`), but the
code already contains `ENET_PACKET_FLAG_SENT` (upstream 4ce4aac, 2013-02-27) and the state
cleanups from 9185dc8 (2013-01-07), and lacks 714f403 (2013-03-23). It matches upstream as of
about the 1.3.7 release (2013-03-06). Latest release: v1.3.18 (2024-04-14, tag commit 2662c0de09);
master has further fixes after that.

Sources: ChangeLog https://github.com/lsalzman/enet/blob/master/ChangeLog ,
history https://github.com/lsalzman/enet/commits/master/protocol.c ,
compare https://github.com/lsalzman/enet/compare/v1.3.18...master ,
Debian 1.3.18 source https://sources.debian.org/src/enet/1.3.18%2Bds-1/protocol.c ,
NVD https://nvd.nist.gov/vuln/detail/CVE-2006-1194 and https://nvd.nist.gov/vuln/detail/CVE-2006-1195 .

Missing upstream changes that matter for the receive path (most relevant first):

| Upstream commit | Date / release | What it fixes | Effect here |
|---|---|---|---|
| [ea8d41f](https://github.com/lsalzman/enet/commit/ea8d41f65c) + [5181443](https://github.com/lsalzman/enet/commit/518144338d) | 2014-04, 1.3.12 | `maximumPacketSize` (32 MiB default) and `maximumWaitingData` limits in all send handlers and fragment handlers | Fixes M2; also bounds memory held by out-of-order reliable commands |
| [d7e5470](https://github.com/lsalzman/enet/commit/d7e5470cf7) | 2023-02-05, 1.3.18 | reliable SEND_FRAGMENT: `fragmentLength <= 0`, `totalLength < fragmentCount` | Fixes L4 (reliable) |
| [657eaf9](https://github.com/lsalzman/enet/commit/657eaf97d9) | 2024-11-14, master only | same checks for SEND_UNRELIABLE_FRAGMENT | Fixes L4 (unreliable) |
| [7c07702](https://github.com/lsalzman/enet/commit/7c07702b97) | 2024-06-10, master only | `1 << 31` signed shift UB in fragment bitmap and window masks (`1u`) | UB at `protocol.c:602-605` and in unsequenced window; compilers may miscompile |
| [6ef4e7d](https://github.com/lsalzman/enet/commit/6ef4e7d277) | 2014-09-29, 1.3.13 | at most 256 datagrams per `enet_host_service` receive pass | Vendored `for (;;)` at `protocol.c:1197` lets a UDP flood starve the game loop |
| [2a85cd6](https://github.com/lsalzman/enet/commit/2a85cd6445) | 2023-07-24, 1.3.18 | truncated datagram (MSG_TRUNC / WSAEMSGSIZE / MSG_PARTIAL) skipped instead of returning -1 | Vendored `unix.c:380`, `win32.c:306` make one oversized datagram abort the service call |
| [84a4ac7](https://github.com/lsalzman/enet/commit/84a4ac70ab) | 2013-11-27, 1.3.11 | DISCONNECT while CONNECTING moves the peer to zombie | Connection state handling during login |
| [4d7b801](https://github.com/lsalzman/enet/commit/4d7b80152b) and duplicatePeers | 2013-08, 1.3.9 | limit connections per address | Server side only |
| [c44b7d0](https://github.com/lsalzman/enet/commit/c44b7d0f7f) | 2024-03-05, 1.3.18 | unaligned checksum read/write | Not used (no checksum set) |
| [80103c8](https://github.com/lsalzman/enet/commit/80103c873d), [c30a17a](https://github.com/lsalzman/enet/commit/c30a17ac8a) | 2024-05-20, master | EINTR handling | Robustness |
| [0b924c7](https://github.com/lsalzman/enet/commit/0b924c79ce) | 2024-06-29, master | `enet_packet_resize` safety | Not called by PVS |
| [a52811e](https://github.com/lsalzman/enet/commit/a52811ef27), [1e80a78](https://github.com/lsalzman/enet/commit/1e80a78f48) | 2024-07-24, master | `totalWaitingData` accounting | Needed once the 1.3.12 limits are in |
| 1.3.14 to 1.3.17 (b8713bd, 47d2e19, 0d1fb32, 4de13a2 and throttle/RTT commits) | 2019-2020 | disconnect_later, queue ordering, reliable window stalls | Stability, not parsing |
| [5a9c537](https://github.com/lsalzman/enet/commit/5a9c537fd4) | 2026-06-23, master | sender used `NET_TO_HOST_32` for `fragmentOffset` | Same byte swap either way; cosmetic |

CVE checks in the vendored code:

- CVE-2006-1194 (signedness in `enet_protocol_handle_incoming_commands`): fixed. Command size comes
  from the unsigned `commandSizes[]` table, `commandNumber >= ENET_PROTOCOL_COMMAND_COUNT` is
  rejected (`protocol.c:1074`), `currentData + commandSize` is bounded (`:1078`), and every data
  handler checks `*currentData` against both ends of the buffer (`:423-426`, `:451-454`,
  `:501-504`, `:536-539`, `:651-655`). `channelID >= peer->channelCount` is checked in every send
  handler (`:417`, `:445`, `:495`, `:530`, `:643`).
- CVE-2006-1195 (huge `totalLength` in `enet_protocol_handle_send_fragment`): partly fixed.
  `fragmentCount <= 1M`, `fragmentNumber < fragmentCount`, `totalLength <= 1 GiB`,
  `fragmentOffset < totalLength` and `fragmentLength <= totalLength - fragmentOffset` are checked
  (`:557-561`, `:676-680`), but a 1 GiB allocation with `abort()` on failure is still possible.
  That is M2; upstream 1.3.12 closes it with `maximumPacketSize`.

Recommendation: move to v1.3.18 plus master commits 657eaf9 and 7c07702 (or current master), set
`host->maximumPacketSize` and `host->maximumWaitingData` small in `PVS_Client::initNetwork()`, and
install a non-aborting `no_memory` callback.

## Self-review

Changes after re-reading the report:

- L3 was medium in the first draft. Downgraded to low: it needs the client's address and port plus
  inbound reachability, and the login is already plaintext to anyone on path.
- M1 kept at medium, not high: the memory error is traced, but the trigger needs several attacker
  connections and a correctly predicted room name (or a malicious server).
- M2 kept at medium with 80%: the allocation and `abort()` path is in the code, but whether the
  allocation actually fails depends on the platform. On 64-bit Linux with overcommit it may not.
- H1 is a flaw in the reference server in this repo. I could not check the closed production
  server, so the client-side impact assumes it behaves the same.
- The `getVoicePattern(-1)` read, the spectate state issues and the PT_PEERJOINCHANNEL status byte
  stay under "Needs manual check" or the review notes because I could not prove reachability.
- Nothing in this report is called exploitable for code execution. M1 is a double free with a
  vtable call, but I did not try to turn it into one.

Not verified:

- No MSVC build. The C4244 note is from reading the code, not from a compiler.
- No run against a live or captured server, and no packets from b31 or older clients.
- No dynamic testing of ENet (M2, L4, session injection); everything there comes from reading
  `protocol.c`, `peer.c`, `packet.c` and `callbacks.c`.
- Qt rich-text resource loading (UNC images) not tested.
- Only the client-facing handlers were reviewed in depth. `PVS_Server.cpp` was read only for the
  sender-id and description handlers, not audited line by line.
- Replay loading (`Game.cpp:1259-1430`) was only checked for message NUL termination, since it is a
  file input and outside this network scope.
- Re-entrancy through nested modal event loops was traced for logout and disconnect only.
