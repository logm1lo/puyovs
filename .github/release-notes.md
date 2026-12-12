PuyoVS @VERSION@, the security-maintained fork of Puyo VS. It plays on the existing servers (bayoen.fr) and can host private, encrypted rooms for friends.

## Downloads

| File | For |
|---|---|
| `PuyoVS-@VERSION@-windows-x64-setup.exe` | Windows 10 and 11. Installs for your user only, no admin rights needed. |
| `PuyoVS-@VERSION@-windows-x64.zip` | Windows without installing. Unpack it inside your own user folder, not directly under `C:\`. |
| `PuyoVS-@VERSION@-x86_64.AppImage` | Linux with glibc 2.39 or newer (Ubuntu 24.04, Debian 13, current Fedora and Arch). Uses the system's OpenSSL. |
| `PuyoVS-@VERSION@-x86_64.flatpak` | Linux, sandboxed. Install with `flatpak install --user PuyoVS-@VERSION@-x86_64.flatpak`; the KDE runtime comes from Flathub. |
| Arch Linux | The `PKGBUILD` in the repository. |

@SIGNING_NOTE@ See [docs/code-signing.md](https://github.com/logm1lo/puyovs/blob/v@VERSION@/docs/code-signing.md).

## Checking a download

`SHA256SUMS` lists the checksum of every file, and every file has a signed build provenance attestation from this repository's release workflow:

```
sha256sum -c --ignore-missing SHA256SUMS
gh attestation verify PuyoVS-@VERSION@-x86_64.AppImage -R logm1lo/puyovs
```

`puyovs-@VERSION@.cdx.json` is the CycloneDX SBOM: the libraries in the source tree and the ones each package ships (Qt, OpenSSL and the MSVC runtime on Windows, Qt and Ubuntu libraries in the AppImage, the Flatpak runtime).

## Updating

The Windows installer version and the AppImage update themselves from 32.2.0 on: the game asks, then downloads, checks the signed `update.json` and installs. Earlier versions need this one installed by hand once.

## Reporting a security problem

Please use [private vulnerability reporting](https://github.com/logm1lo/puyovs/security/advisories/new), not a public issue. See [SECURITY.md](https://github.com/logm1lo/puyovs/blob/v@VERSION@/SECURITY.md).

