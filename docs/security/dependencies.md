# Dependencies

Checked on 2026-12-08 against OSV, NVD, distribution trackers and upstream release pages. CVE
lists for old vendored code are rarely complete, so "no known CVE" is not "safe". Reachability
says whether data an attacker controls can get to the code in the Qt client (`PuyoVS`), the SDL
client (`vs2`, ClientNG) or both.

Generate a CycloneDX SBOM for a release with `tools/gen-sbom.py -o puyovs-<version>.cdx.json`
(standard library only). Vendored copies have no git metadata and are listed by hand in the
script; update its table together with the one below.

## Submodules (pinned by commit)

| Library | Pin | Latest checked | Used by | Untrusted input reaching it | Known issues at the pin | Action |
|---|---|---|---|---|---|---|
| ENet | `5a9c537` (1.3.18 + 17) | same | PuyoVS | Every UDP packet from the server | None known | Done (`897824d`). Packet size and waiting data are capped in `PVS_Limits.cpp` |
| jsoncpp | `69098a1` (1.9.5 + 6, 2023-06) | 1.9.6 released; 1.9.7 referenced by Aikido | PuyoVS | Language packs, Settings.json | AIKIDO-2024-10261 (out-of-bounds read, up to 1.9.5, fixed in 1.9.6); AIKIDO-2026-10453/10454 (up to 1.9.6). No CVE ids. Whether the six commits after 1.9.5 include the 1.9.6 fix is not checked | Update to the newest tag. Exposure is already reduced: size 4 MiB, depth 64, no exceptions (`b181778`) |
| zlib-ng | `b56a2fd` (2.0.6, 2021-12) | 2.2.x | Puyolib (replays), libspng | Replay blocks through `uncompress()` | CVE-2022-37434 needs `inflateGetHeader()`, which nothing here calls: not reachable | Update to the current 2.2 release in the next dependency pass |
| SDL2 | `8c9beb0` (2.24.0, 2022-08) | 2.32.x | Inputlib (joysticks) in PuyoVS; all of vs2 | Joystick input only in PuyoVS. vs2 does not load BMPs from packs | CVE-2022-4743 (leak in GLES texture creation, fixed in 2.26.0); older surface CVEs fixed before 2.24 | Update to 2.32.x. Low priority for PuyoVS |
| SDL_ttf | `4a318f8` (2.22.0) | 2.24.x | vs2 only | Fonts shipped in Assets (not from packs) | Bundles FreeType 2.13.2: CVE-2026-23865 (out-of-bounds read in variable font tables, fixed in 2.14.2). CVE-2025-27363 does not apply to 2.13.2 | Update SDL_ttf and its FreeType when ClientNG is built for release. Not in PuyoVS |
| libspng | `adc9439` (0.7.4 + 2) | 0.7.4 | vs2 only | PNG images from packs | None found | Keep. Add an image dimension cap where vs2 loads images |
| glm | `cc98465` | n/a | header-only math | None | None | Keep |
| libogg | `be05b13` (1.3.6, 2025-06) | same | Audiolib, only when the system has no libogg (Windows) or with `PVS_BUNDLED_VORBIS` / `PVS_FUZZ` | Every `.ogg` sound and music file | None found (checked 2026-12-09) | Added in `dd101ea`. Same choice as libvorbis |
| libvorbis | `c2aa86b` (1.3.7 + 21, master, 2025-03) | 1.3.7 is the last release (2020-07) | Audiolib, same as libogg | Every `.ogg` sound and music file, including character and sound packs | CVE-2026-137079 (stack overflow in `_ov_getlap`, lapped seeks only) and CVE-2026-137078 (over-read in `ov_time_tell`), both unfixed in every version and not reached by `VorbisReader`. Fuzzing found three more (file-parser-findings 18 to 20) | Replaced stb_vorbis (`7a889da`). Master pinned for its undefined-shift fixes (`f4b0db1`). Two local fixes are applied to the bundled build at configure time (`10d3407`, `61ca1b5`). `VorbisReader` avoids 18 and 20 itself (`61ca1b5`, `85315cc`), so the system library on Linux is covered for those; 19 (a small leak) stays there. Fuzzed (`fuzz_vorbis`). Builds the project ships (the `linux-release` preset, the Flatpak manifest, Windows) use the bundled copy with the fixes; distro packages such as the PKGBUILD use the system library. Move to the next release when one ships, and re-check the two local fixes against it |

## Vendored copies (no history)

| Library | Version | Used by | Untrusted input | Known issues | Action |
|---|---|---|---|---|---|
| stb_vorbis (`Audiolib/minivorbis.cpp`), removed | 0.99996 (2007) | Audiolib (PuyoVS and vs2) | Every `.ogg` sound and music file, including character and sound packs | This predates every published stb_vorbis fix: CVE-2019-13217 to 13223 (fixed in 1.17), CVE-2023-45675 to 45682 (affect up to 1.22; fixes exist only as downstream patches, for example sezero/stb and libxmp). Hardened here: the comment reader (`8fa991b`), empty Ogg pages (`9e79690`), repeated floor1 X values (`83f2d88`, the fix from 1.25) | Done: replaced by libvorbis and libogg (`7a889da`) |
| vgmstream (`ThirdParty/vgmstream`) | about r992 (2012) | Audiolib | Music files | 2026 CVEs are in Relic, G.722.1, Vorbis and MPEG code, which is not compiled or not reachable here. The 2012 meta parsers have had no review | Allowlist: only wav, vag, dsp, stm, adx and xa reach vgmstream (this batch). Update to r2168 with only those metas in Phase 3 |
| minimp3 (`Audiolib/minimp3.c`) | 2007 | compiled into Audiolib, never called | None | Unreviewed | Remove from the build |
| speex resampler (`Audiolib/speex`) | unknown | Audiolib | Sample rate and channel count, now range-checked in `stream.cpp` (`81b4421`) | None known | Keep |
| TinyThread++ | 1.1 | Audiolib | None | None | Replace with `std::thread` during the Qt 6 port |
| TinyXML | 2.6.2 | removed in this batch | was: animation.xml | CVE-2021-42260; out-of-bounds read in `ReadText` shown by `Tests/test_animation.cpp` | Done: replaced by `QXmlStreamReader` with size, depth and element limits |

## System libraries

| Library | Where it comes from | Notes |
|---|---|---|
| Qt 6 (6.4 or newer; 6.12 on the development machine) | Distribution packages on Linux. On Windows, CI installs the official Qt 6.10.3 MSVC 2022 x64 build with aqtinstall. Not 6.12: from 6.11 on Qt's Windows repository is split per architecture, and aqtinstall 3.3.0 can't read that yet (miurahr/aqtinstall#959). The Qt version shipped in the Windows release is decided with the release packaging | Ported in `a696349` (QOpenGLWidget renderer) and `6805ea3` (Qt 6 build); Qt 5 is no longer supported. The Flatpak manifest and the Nix flake still name Qt 5.15 and are replaced in Phase 6 stage 2; upstream's `compile.yml` is replaced by `ci.yml` |
| QtKeychain | Distribution package (`qtkeychain-qt6`), optional | Used when found (`adaea4f`, `6805ea3`). When the keychain does not answer (on Linux: no Secret Service running), the login hash goes to `Settings.json`, bound to its server and user, and the file is written with mode 0600 (`2df2040`, `98d9f2f`) |
| OpenSSL (3.0 or newer; 4.1.1 on the development machine), https://github.com/openssl/openssl, Apache-2.0 | Distribution packages on Linux (`libssl-dev`, `openssl-devel`, `openssl`). On Windows, CI builds 3.5.10 LTS (supported to April 2030) from the official release tarball, checked against a pinned SHA-256 and the release signature, on every CI run (`.github/ci/build-openssl.ps1`). Qt's own Windows package (`tools_opensslv3_x64`) is 3.0.16, from a branch that went out of support in September 2026, so it is not used | Private rooms: Qt's OpenSSL TLS backend carries the connections (TLS 1.3 only), and the room host makes its P-256 key and certificate with libcrypto, which Qt has no API for. Built with `OPENSSL_API_COMPAT=30000` and `OPENSSL_NO_DEPRECATED`, so only APIs in both 3.x and 4.x are used. `test_tls_backend` fails when the backend, TLS 1.3 or libcrypto 3 is missing. The Windows release (stage 2) must ship the same build with an OPENSSLDIR that ordinary users can't write to |
| OpenGL, ALSA/PulseAudio, X11/Wayland | System | Not bundled |

## CI tools (`.github/`)

Only used to build and check the code on GitHub; nothing here ships in the game. Every action is
pinned to the full commit SHA of its release tag (checked with `gh api` on 2026-12-10), with the
tag in a comment. Dependabot proposes updates for the actions and submodules. The container image
digests in `ci.yml` are bumped by hand.

| Name | Version | Upstream | License | Why |
|---|---|---|---|---|
| actions/checkout | v7.0.1 (`3d3c42e`) | https://github.com/actions/checkout | MIT | Checks out the repo and submodules, without keeping the token (`persist-credentials: false`) |
| actions/upload-artifact | v7.0.2 (`cf430e0`) | https://github.com/actions/upload-artifact | MIT | Keeps the test log of a failed job for 7 days |
| github/codeql-action | v4.39.6 (`8195958`) | https://github.com/github/codeql-action | MIT | C/C++ code scanning (`security-extended` queries), and uploading the Scorecard results |
| actions/dependency-review-action | v5.0.1 (`bbc44d1`) | https://github.com/actions/dependency-review-action | MIT | Fails a PR that adds a dependency with a known moderate or worse vulnerability |
| ossf/scorecard-action | v2.6.0 (`23f22cd`) | https://github.com/ossf/scorecard-action | Apache-2.0 | Weekly supply-chain checks of the repo settings and workflows |
| aqtinstall | 3.3.0 (PyPI) | https://github.com/miurahr/aqtinstall | MIT | Installs the official Qt binaries on the Windows runner. Installed with `pip --require-hashes --only-binary=:all:` from `.github/ci/aqt-requirements.txt`, which pins it and its 23 dependencies by SHA-256. One of them, backports.zstd 1.8.1 (https://github.com/rogdham/backports.zstd, PSF-2.0), is what py7zr uses to unpack Qt's archives on Python below 3.14. aqtinstall checks each Qt archive against the SHA-256 in Qt's own repository index (over HTTPS) |
| NASM | 3.02 (2026-06-29) | https://www.nasm.us/ (https://github.com/netwide-assembler/nasm) | BSD-2-Clause | Assembler for OpenSSL's assembly code on the Windows runner, so the build uses AES-NI and the other constant-time implementations instead of table-based C. Downloaded from nasm.us by `.github/ci/build-openssl.ps1` and checked against a pinned SHA-256. NASM does not sign its builds, so the hash was taken from the official HTTPS download when pinning |
| OpenSSL release key | primary `B146 647E 45A7 B339 47AB 226B 2A2C 87D1 6169 2D40` | https://openssl-library.org/source/pubkeys.asc | n/a | `.github/ci/openssl-release-key.asc`, used by `build-openssl.ps1` to check the release signature with Git for Windows' gpg. The fingerprint matches the downloads page and `doc/fingerprints.txt` at the release tag. The signing subkey expires 2027-05-26; after that the script still accepts the signature (`EXPKEYSIG`) only with a valid signature by this primary key, and the tarball hash is pinned regardless |
| Container images | `ubuntu:24.04`, `debian:13`, `fedora:45`, `archlinux:latest`, each pinned by digest | Docker Hub official images | Various (distribution licenses) | The Linux build matrix. Ubuntu 24.04 is the oldest Qt we support (6.4) |

MSVC itself comes from the `windows-2025` runner image; its environment is set up with Visual
Studio's own `vswhere` and `vcvars64.bat`, so no third-party action is involved.

## Update order

1. vgmstream r2168 with only the allowlisted metas (or drop it and keep wav plus Ogg).
2. jsoncpp to the newest tag.
3. Qt 6: done for Linux (`6805ea3`). Windows builds with Qt 6.10.3 in CI; move to 6.12 when an aqtinstall release reads the new repository layout.
4. SDL2 2.32.x and zlib-ng 2.2.x.
5. SDL_ttf/FreeType and libspng before ClientNG ships.
6. libvorbis: the next upstream release, when there is one (stb_vorbis, formerly first, is done).

Sources: [OSV CVE-2022-37434](https://osv.dev/vulnerability/CVE-2022-37434),
[Snyk SDL (conan)](https://security.snyk.io/package/conan/sdl),
[Mageia bug for CVE-2022-4743](https://bugs.mageia.org/show_bug.cgi?id=31418),
[CVE-2026-23865](https://packages.altlinux.org/en/vuln/CVE-2026-23865),
[Debian CVE-2025-27363](https://security-tracker.debian.org/tracker/CVE-2025-27363),
[AIKIDO-2024-10261](https://intel.aikido.dev/cve/AIKIDO-2024-10261),
[AIKIDO-2026-10454](https://intel.aikido.dev/cve/AIKIDO-2026-10454),
[jsoncpp releases](https://www.github.com/open-source-parsers/jsoncpp/releases),
[OSV CVE-2023-45675](https://osv.dev/vulnerability/CVE-2023-45675),
[Debian CVE-2023-45682](https://security-tracker.debian.org/tracker/CVE-2023-45682),
[sezero/stb fix commit](https://www.github.com/sezero/stb/commit/65cae52dda8a00129310e8a1ce6578121003e2b3),
[vgmstream releases](https://github.com/vgmstream/vgmstream/releases),
[OSV CVE-2026-137079](https://osv.dev/vulnerability/CVE-2026-137079),
[OpenCVE CVE-2026-137078](https://app.opencve.io/cve/CVE-2026-137078),
[libogg 1.3.6 update notes (openfl/lime #2722)](https://github.com/openfl/lime/issues/2722).
