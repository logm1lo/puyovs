# Updates

## What ships now: notify-only release check

The old auto-updater (`Client/updatedialog.*`, `updaterldb.*`, `updaterudb.*`) is gone. It
downloaded files over HTTPS with no signature, wrote them to paths named by the server's
`update.udb`, could restart itself elevated through `gksu`/`osascript`, and accepted a
`--remove-cruft <paths>` argument that deleted any file. Anyone who controlled `upd.puyovs.com`,
or its DNS, could replace the game binary on every machine that updated.

`Client/releasecheck.cpp` replaces it:

1. One HTTPS GET to `https://api.github.com/repos/<PVS_RELEASE_REPO>/releases/latest` at start.
2. Redirects that go from https to http are refused (`NoLessSafeRedirectPolicy`), the transfer
   times out after 10 s, and the body is capped at 256 KiB.
3. The JSON must be an object with a `tag_name` of at most 64 characters, not a draft or
   prerelease, and an `html_url` on `https://github.com/<repo>/releases/...` with no user info
   or port.
4. If the tag is a newer version than the build, a plain-text dialog offers to open that page in
   the browser. Nothing is downloaded or run.

It is off when built with `-DPVS_RELEASE_CHECK=OFF` (distro packages update through the package
manager) and can be switched off in Settings ("Tell me when a new version is released").
Tests: `Tests/test_releasecheck.cpp`.

What it still trusts: GitHub's TLS certificate and GitHub itself to return the right latest
release. The worst a hostile response can do is show a wrong version number with a link to a
release page of this repository.

## Signed updates (from 32.2.0)

The Windows installer and the AppImage update themselves. The Windows zip, Flatpak, Arch and
other distro packages keep the notice above: Flathub and pacman update those, and the zip has no
fixed place to update.

Code: `Client/updatecheck.cpp` (the checks, no networking, tested in `Tests/test_updater.cpp`
and fuzzed by `fuzz/fuzz_update_manifest.cpp`) and `Client/updater.cpp` (download and install).

### The key

- Ed25519. The client verifies with OpenSSL (`EVP_DigestVerify`), which it already links. The
  maintainer signs with the `openssl` command line. No new dependency.
- `tools/make-update-key.sh` makes a key. There are two: a primary used for signing and a backup
  kept somewhere else (a USB stick or a password manager). Both public keys are compiled in
  (`Client/updatekeys.h`); a manifest signed by either is accepted.
- Each key file is encrypted with a passphrase (`openssl genpkey -aes-256-cbc`), so a copied
  file alone can't sign. `sign-release.sh` asks for it.
- The private keys stay on the maintainer's computer. CI never holds them, so a compromised
  workflow or GitHub token can publish files but can't make the game install them.
- A build with no keys in `updatekeys.h` never installs anything and shows the notice.

### Release steps

1. Push the tag. The release workflow builds everything, attests it and makes a draft release.
2. Run `tools/sign-release.sh <version> <primary key>`. It downloads the draft's setup and
   AppImage into a new empty folder, checks them against `SHA256SUMS` and checks their build
   provenance (`release.yml` at `refs/tags/v<version>`, GitHub-hosted runners only). It writes
   `update.json`:

   ```
   {"format":1,"version":"32.2.0","expires":"<today + 180 days>",
    "files":{"windows-setup":{"name":"PuyoVS-32.2.0-windows-x64-setup.exe","size":N,"sha256":"..."},
             "appimage":{"name":"PuyoVS-32.2.0-x86_64.AppImage","size":N,"sha256":"..."}}}
   ```

   It signs the exact bytes, checks the signature, and uploads `update.json` and
   `update.json.sig` (the base64 signature) to the draft.
3. Publish the draft. Clients only see a release once it is published, and by then it has both
   files.

A release without the two files still shows up in the notice, and the updater says it is not
signed and offers the release page.

### What the client does

When the release check finds a newer tag, the build has keys, the setting "Tell me when a new
version is released" is on, and the running copy is one of the two kinds below:

1. It asks: Update, Later or Release notes. Nothing happens without a click.
2. It downloads `update.json` and `update.json.sig` from
   `https://github.com/<repo>/releases/download/<tag>/`: HTTPS only, no redirect to http, 15 s
   transfer timeout, 16 KiB and 1 KiB caps. The tag must look like `v1.2.3` before it goes into
   a URL.
3. It checks the signature before reading the manifest (`checkManifest` does the three steps
   in order, and the tests check the order). Then the manifest must parse strictly
   (exact keys, `format` 1, a plain `a.b.c` version, a real date, and for each file the expected
   name for that version, a size from 1 byte to 512 MiB and a lowercase hex SHA-256). The
   version must equal the release tag, be newer than the running build and not older than the
   newest signed version this install has seen (`launcher/highestseen`). The manifest must not
   be past its expiry date. Only then is `highestseen` raised.
4. It downloads the one file this install needs into a `QSaveFile` and stops once more bytes
   arrive than the manifest says. A progress dialog has Cancel. It is not modal, because a modal
   one runs the event loop inside each progress update.
5. It checks the size and SHA-256 of the saved file. A mismatch deletes it.
6. It installs:
   - **AppImage.** Only when `$APPIMAGE` names a regular file (not a symlink) ending in
     `.AppImage`, the file and its folder are writable by the user, this process runs from the
     `$APPDIR` mount, and it isn't Flatpak. The download goes next to the AppImage as
     `.<name>.part` and gets mode 0755. The current file is hard-linked as `<file>.old`, then
     the download is renamed over the current file with `rename(2)`, which replaces it in one
     step, so the AppImage path always holds a whole file. The game offers to restart. The new
     copy starts without `APPDIR`, `APPIMAGE`, `ARGV0` and `OWD`, and without path entries
     inside the old mount, which another user could create once it is gone. `<file>.old` is
     removed on the next start.
   - **Windows installer.** Only when `unins000.exe` is next to the game and the game is under
     `%LOCALAPPDATA%\Programs` (the per-user install). The setup is saved to
     `<data folder>/Updates/`, opened again with write sharing denied, checked again, and
     started with `/SILENT /SP- /SUPPRESSMSGBOXES /NOCANCEL /CLOSEAPPLICATIONS /NORESTART
     /UPDATEDBYGAME=1`. The game quits. The installer's second `[Run]` entry starts the game
     again only for a silent install with `/UPDATEDBYGAME=1`, so other silent installs (scripts,
     winget) don't start it. Old setups in `Updates/` are deleted on the next start.

The clean-up on start runs even when release checks are switched off.

Nothing is elevated, and nothing is written outside the AppImage's folder or the data folder.

### What this covers (TUF attack list)

| Attack | Covered by |
|---|---|
| Arbitrary software installation | Ed25519 signature over the manifest, size and SHA-256 of the file |
| Rollback | Version must be newer than the build and not older than the highest signed version seen |
| Indefinite freeze | Manifest expiry date (180 days) |
| Endless data | Size caps on the manifest and signature, download stopped past the signed size |
| Mix and match | One manifest names both files of a release; the version must equal the release tag |
| Slow retrieval | Transfer timeouts; the next start tries again |
| Fast-forward | `highestseen` is raised only after the signature and the version rules pass |
| Key compromise | Partly. See below |

### Not covered

- **A stolen primary key.** Whoever has it can sign an update that clients install, until a
  client release drops that key. The backup key covers a lost key, not a stolen one. TUF's root
  role and threshold signatures would cover this and are more than this project needs today.
- **No Authenticode check on Windows.** The project has no code-signing certificate (SignPath
  Foundation declined for now; see `docs/code-signing.md`). The Ed25519 signature is the only
  check on the setup.
- **Other programs running as the same user.** They could change the AppImage or the data
  folder anyway; the updater doesn't protect against them. On Windows the setup is held with
  write sharing denied between the check and the start, but not after the game quits.
- **Not yet tried on a real release:** that `gh release download` and `gh release upload` find a
  draft by its tag, and that the silent setup never stops on a hidden "files in use" prompt. Check
  both with the first signed release.
- **GitHub's TLS and GitHub itself** still decide which release is "latest". They can withhold
  an update (freeze, until the manifest expires) but can't make the game install a file that
  isn't signed.
- 32.1.1 and older can't update themselves: the first version with the updater is installed by
  hand once.

### Not planned

- Delta updates.
- Background or silent updates without asking.
- Updating mods, characters or music. Those stay manual.
