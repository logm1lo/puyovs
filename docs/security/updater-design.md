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

## If auto-update is wanted later

Do not bring back the old updater. A replacement must have all of the following before it is
merged.

### Signed manifest

- Releases publish `manifest.json`: version, release date, expiry date, and for each platform
  the file name, size and SHA-256 of the archive.
- The manifest is signed with minisign (Ed25519). The public key is compiled into the client.
  The private key is kept offline, not in CI secrets. A second key is compiled in as a backup so
  a lost key does not strand users.
- The client checks, in order: signature, expiry (refuse a manifest past its expiry date), version
  (refuse anything not newer than the installed one, and remember the highest version seen so an
  old signed manifest cannot be replayed), then size and SHA-256 of the download.

### Install

- Download to a temporary file in the install directory's parent, verify, then swap with an
  atomic rename. Keep the previous version until the new one has started once.
- Never write outside the install directory. File names come from the signed manifest and are
  still checked against `[A-Za-z0-9._-]` with no path separators.
- Never elevate. Portable and per-user installs update in place; system installs (Program
  Files, /usr) are left to the installer or package manager and only get the notice.
- On Windows the new executable must also carry a valid Authenticode signature from the project
  certificate (SignPath Foundation) before it is started.

### What this covers (TUF attack list)

| Attack | Covered by |
|---|---|
| Arbitrary software installation | Signature over the manifest, SHA-256 of every file |
| Rollback | Version must be newer than installed and than the highest version seen |
| Indefinite freeze | Manifest expiry date |
| Endless data | Size from the signed manifest, download aborted past it |
| Mix and match | One manifest signs every file of a release together |
| Slow retrieval | Transfer timeout, retry on next start |
| Fast-forward | Highest-seen version is only raised after the signature checks out |
| Key compromise | Offline key, backup key compiled in; not covered: a compromised signing key with no client update to revoke it (TUF solves this with a root role and threshold signing, which is more than this project needs today) |

### Not planned

- Delta updates.
- Background or silent updates.
- Updating mods, characters or music. Those stay manual.
