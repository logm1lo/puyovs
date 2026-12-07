# Security rules for this repo

Threat model: PuyoVS is a networked C++/Qt game. Treat ALL of these as attacker-controlled:
network packets (ENet / PVS_ENet), server messages, chat text, usernames, room names,
replay files, character/skin/background/music mods (PNG, XML, JSON, audio parsed by vgmstream),
language JSON, Settings.json, release-check responses, and anything received in a self-hosted room.

Code layout: networking in `PVS_ENet/` (ENet wrapper) and `ThirdParty/enet/`, UI in `Client/`,
game logic in `Puyolib/`, vendored libraries in `ThirdParty/` (SDL, SDL_ttf, jsoncpp, zlib-ng,
libspng, glm, vgmstream, enet). Attack surface map: `docs/security/attack-surface.md`.

When writing or changing code:
- Validate every length, count, index and offset read from external data before use. Check for integer overflow before multiplying or adding sizes.
- Never use strcpy, strcat, sprintf, gets, scanf("%s"), or unbounded memcpy on external data. Prefer std::string, std::vector, std::span-style (pointer + size) APIs, QByteArray with explicit size checks.
- No raw new/delete for owned memory. Use std::unique_ptr / std::vector. For QObjects, use parent ownership, deleteLater(), and QPointer when a pointer can outlive its target.
- Every file path built from external input must be normalized and checked to stay inside its intended base directory (reject "..", absolute paths, drive letters, UNC paths, symlinks out).
- Set hard size limits on everything loaded from disk or network (max packet, max file, max image dimensions, max JSON depth, max entries).
- Untrusted text shown in Qt widgets must be plain text: setTextFormat(Qt::PlainText) or .toHtmlEscaped(). Never let chat or usernames render as rich text.
- Network downloads: HTTPS only, no ignoreSslErrors(), no http fallback, verify a signature on anything executed or installed.
- No secrets, tokens or passwords in source, logs or crash dumps. Never log passwords.
- Don't add a dependency without telling me: name, version, upstream URL, license, and why. Check it exists (no hallucinated packages). Pin versions.
- Code must build warning-clean on GCC/Clang (Linux) and MSVC (Windows). Don't disable hardening flags to fix a build error.
- For every security fix, add a regression test or fuzz seed that fails before the fix.
- If you are unsure whether something is safe, say so and explain the risk. Don't guess.

# Working rules

- Audits write findings to `docs/security/*.md` with file:line, CWE, severity, a two-sentence exploit scenario and confidence. Only findings at 80% confidence or higher are reported as real; the rest go under "Needs manual check".
- Review every change from a fresh context (`/security-review`) before merging.
- Mod packs, replays and PRs from strangers are untrusted input: handle them only in a sandbox.
- Writing style for docs and commit messages: plain wording, no em dashes, no filler.
