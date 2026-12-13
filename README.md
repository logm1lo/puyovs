# Puyo VS [![CI](https://github.com/logm1lo/puyovs/actions/workflows/ci.yml/badge.svg)](https://github.com/logm1lo/puyovs/actions/workflows/ci.yml)

Puyo VS is a free, open-source falling-block puzzle game for Windows and Linux: drop pairs of colored blobs, connect four of a color to pop them, and build chains to send garbage to your opponent. Play online on the existing Puyo VS servers, host a private room for friends, or play offline against the computer (easy, normal or hard), or watch computer players play each other. Downloads are on the [releases page](https://github.com/logm1lo/puyovs/releases/latest); the project page is [logm1lo.github.io/puyovs](https://logm1lo.github.io/puyovs/).

This is a maintained fork of the Puyo VS 2 source code. Puyo VS 2 was originally written by [Hernan](https://twitter.com/HernanZh/) with some contributions from other developers. It is a fan-made game, not made or endorsed by SEGA; Puyo Puyo is a trademark of SEGA.

**Note**: There is no longer support for the QMake build system. Sorry! You may continue to use Qt Creator with CMake instead. If you have any issues using CMake, please file issues; we would like full parity with QMake as soon as possible.

**Note**: _Some dependencies now use submodules._ Please use:

```
git submodule update --init --recursive
```

to grab submodules.

## Trademark Notice
"Puyo Puyo" is a registered U.S. trademark of SEGA CORPORATION since 2017. Puyo VS is not endorsed or related to SEGA CORPORATION in any way.

## Installing

Releases are on the [releases page](https://github.com/logm1lo/puyovs/releases). Each one has:

- `PuyoVS-<version>-x86_64.AppImage`: Linux, any distribution with glibc 2.39 or newer (Ubuntu 24.04, Debian 13, current Fedora and Arch). It uses the system's OpenSSL 3, so `libssl.so.3` must be installed; on Arch that is the `openssl-3` package. Make it executable and run it.
- `PuyoVS-<version>-x86_64.flatpak`: install with `flatpak install --user PuyoVS-<version>-x86_64.flatpak`. It has no access to your files outside its own folder; music, packs and replays from elsewhere are picked through the file chooser. Gamepads need `flatpak override --user --device=all io.github.logm1lo.PuyoVS`.
- `PuyoVS-<version>-windows-x64-setup.exe`: Windows 10 and 11, installs for your user only (no administrator rights) to `%LOCALAPPDATA%\Programs\PuyoVS`. `PuyoVS-<version>-windows-x64.zip` is the same files without an installer; unpack it inside your own user folder (such as `%LOCALAPPDATA%\Programs`), not in a folder made directly under `C:\` or on a second drive, where other accounts can change files. The files are not code-signed yet, so SmartScreen warns on the first start. Use the checksums and provenance records below to check a download. [docs/code-signing.md](docs/code-signing.md) has the signing plan, its status and the privacy policy.
- Arch Linux: the `PKGBUILD` in this repository (`makepkg -si`), which builds the tagged release against the system's Qt, OpenSSL, SDL2 and libvorbis. An AUR package is planned but not published yet; until it is, a `puyovs` package on the AUR is not from this project.

There is no Nix package any more: the old flake was for Qt 5 and was never built for this fork.

### Updates

From 32.2.0 on, the Windows installer version and the AppImage update themselves. When a new version is out, the game asks first. If you say yes, it downloads the new version, checks that it is signed with the project's release key and matches the signed size and SHA-256, then installs it and restarts. Nothing is installed if a check fails; you get the release page instead. The Windows zip, Flatpak and Arch package only show a notice, since you update those yourself or through Flathub or pacman. To turn both off, untick "Tell me when a new version is released" in Settings. Versions before 32.2.0 can't update themselves, so install 32.2.0 by hand once. Details: [docs/security/updater-design.md](docs/security/updater-design.md).

### Checking a download

`SHA256SUMS` lists every file in the release. In the folder with the downloads:

```
sha256sum -c --ignore-missing SHA256SUMS
```

Each file also has a signed build provenance record that says which workflow run and commit built it. With the GitHub CLI:

```
gh attestation verify PuyoVS-<version>-x86_64.AppImage -R logm1lo/puyovs
```

It fails if the file was not built by this repository's release workflow. `puyovs-<version>.cdx.json` is the CycloneDX list of the libraries in the release: those in the source tree, and what each package ships on top (Qt, OpenSSL and the MSVC runtime on Windows, Qt, ICU and Ubuntu libraries in the AppImage, the Flatpak runtime).

## Development Setup

Puyo VS is a C++ application using the Qt framework, built using the CMake build system. Therefore, you need a C++ compiler, a copy of CMake, and an installation of the Qt framework SDK (version 6.4 or newer) to build it. Qt 5 is no longer supported.

Instructions for how to get started are provided here. The TL;DR is: Set up Qt SDK, set up CMake, run the install target once so that assets are available, and the Puyo VS binary is what you want to run.

### Windows

#### Setup Visual Studio 2022

If you have Winget, you can run the following in Windows Terminal:

```
winget install Microsoft.VisualStudio.2022.Community --silent --override "--wait --quiet --add ProductLang En-us --add Microsoft.VisualStudio.Workload.NativeDesktop --includeRecommended"
```

You can [install winget here](https://aka.ms/getwinget) if you don't have it.

#### Setup Qt SDK

We don't recommend them, but the [Qt official download page](https://www.qt.io/download) offers official installers for Qt for various platforms. They are discouraged because they require you to sign in.

**Note**: the minimal Qt SDK builds below are Qt 5.15.2, which this version no longer builds with. Use the official Qt 6 installer until there is a Qt 6 build. The steps are kept for reference.

If you want to avoid this, you can use one of our minimal Qt SDK builds:

1. [Download](https://github.com/puyonexus/qt-sdk-builder/releases/latest) the latest build for your platform. For example, on 64-bit Windows, you should use `x64-msvc-static-release` build.

2. Extract the archive to `C:\Qt` using your archiver of choice. (If you can't open the 7-zip file, you can [install 7-zip](https://www.7-zip.org/index.html) and use it.)

3. Find the bin directory of the extracted folder, for example `C:\Qt\Qt-5.15.2\bin`. It should contain a file called `qmake.exe`.

4. [Add the bin directory to your `PATH` environment variable](https://www.computerhope.com/issues/ch000549.htm). You may need to log out and log back in for this to fully take effect. In recent Windows versions, it should be enough to close apps (e.g. Windows Terminal) and start them again to have them see the new `%PATH%`.

You should be done. You can test to make sure by running `qmake --version` - if it prints a QMake version, then you have a Qt SDK installation on your `%PATH%`.

#### Build

##### Using the Command Line

You can build using the command line. Please note that CMake must be installed; you can install CMake with winget or chocolatey, or you can just [install it manually](https://cmake.org/download/). Visual Studio also comes with CMake, but it is only used when using the IDE. (Skip to the section below if you would prefer to use the Visual Studio IDE.)

```pwsh
# Configure build.
cmake -B .build

# Start build.
cmake --build .build --parallel 8 --config RelWithDebInfo

# Install assets (You only need to do this once.)
cmake --install .build --config RelWithDebInfo

# Run build!
.\.build\Client\RelWithDebInfo\PuyoVS.exe
```

> **Note**: You can use configurations other than RelWithDebInfo, but if you are making a Debug build, make sure you use a build of the Qt SDK that contains debug builds. MSVC debug objects have different CRT linkage and cannot be mixed with MSVC release objects. Alternatively, you can just manually specify to use the Release CRT by adding `/MD` to the compiler flags in CMake. Generally, we recommend using `RelWithDebInfo` unless you have a good reason to do otherwise.

##### Using Visual Studio 2022

You can also use Visual Studio 2022 to build and develop Puyo VS. Please keep in mind that the `.build` folder cannot be shared between ordinary CMake and Visual Studio 2022, so delete your `.build` folder prior to switching between them.

1. Go to <u>F</u>ile &rarr; <u>O</u>pen &rarr; C<u>M</u>ake, and open the `puyovs` source folder.

2. Run the "Build All" command (<u>B</u>uild &rarr; Build All, or Ctrl+Shift+B)

3. Run the "Install puyovs" command (<u>B</u>uild &rarr; Install puyovs). You only need to do this once.

4. Set the Startup Item to "PuyoVS.exe (Client\PuyoVS.exe)" and run it!

> **Note**: You may need to re-run code analysis after the build, so that auto-generated MOC and UIC files are included in the database. Otherwise, IntelliSense will output a lot of errors.

##### Using text editors and other CMake IDEs

Other IDEs and text editors that support CMake should work just fine. For most text editors, you will want to generate a `compile_commands.json` file and use the clangd LSP for good code completion.

### Linux

#### Install Dependencies

You need to install GCC, CMake and GNU Make (or, if you prefer, Ninja.) Puyo VS also depends on `libpulse`, `libasound2`, `libx11`, OpenGL (2.0 or newer), Qt 6 (6.4 or newer) and OpenSSL (3.0 or newer, for private rooms), so you need to install the development packages for these. libvorbis and libogg are used from the system when found, and built from the submodules otherwise. QtKeychain is optional: with it, the saved login goes to the system keychain instead of `Settings.json`. The packages vary per distro, but on Ubuntu 24.04 or Debian 12 you can install them with:

```sh
sudo apt update
sudo apt install gcc cmake make pkg-config libpulse-dev libasound2-dev libx11-dev libxext-dev libgl-dev qt6-base-dev libvorbis-dev libogg-dev libssl-dev qtkeychain-qt6-dev
```

On Arch, they can be installed with:

```sh
# This will upgrade your system - check archlinux.org for breakage info first.
# This is done to avoid unsupported "partial upgrades" that can render your system unusable.
# https://wiki.archlinux.org/title/system_maintenance#Partial_upgrades_are_unsupported
pacman -Syu cmake gcc make pkgconf libx11 alsa-lib libpulse qt6-base libvorbis libogg openssl qtkeychain-qt6
```

#### Building

You can build using the command line:

```pwsh
# Configure build.
cmake -B .build

# Start build.
cmake --build .build --parallel 8

# Install assets (You only need to do this once.)
sudo cmake --install .build

# Run build!
./.build/Client/PuyoVS
```

The client runs natively on Wayland and on X11. To force XWayland, start it with `QT_QPA_PLATFORM=xcb`.

With the fcitx5 input method, Qt may print `QObject::startTimer: Timers can only be used with threads started with QThread` when the game exits. That comes from fcitx5's Qt plugin while Qt shuts down, not from Puyo VS, and does no harm.

### macOS

#### Setup XCode

You can install XCode from the Mac App Store. Once installed, you need to run it so that it can install additional tools. You also may need to run `xcode-select` to setup the command line tools.

#### Setup Qt SDK

We don't recommend them, but the [Qt official download page](https://www.qt.io/download) offers official installers for Qt for various platforms. They are discouraged because they require you to sign in.

**Note**: the minimal Qt SDK builds below are Qt 5.15.2, which this version no longer builds with. Use the official Qt 6 installer until there is a Qt 6 build. The steps are kept for reference.

If you want to avoid this, you can use one of our minimal Qt SDK builds:

1. [Download](https://github.com/puyonexus/qt-sdk-builder/releases/latest) the latest build for your platform. For example, on Intel Silicon macOS, you should use `x86_64-static-release` build.

2. Extract the archive using Archive Utility. You can move the resulting folder wherever you want, for example, your home folder.

3. Find the bin directory of the extracted folder, for example `/Users/john/Qt-5.15.2/bin`. It should contain a file called `qmake`.

4. Add the bin directory to your `$PATH` environment variable. You could do this by adding it to your local profile, using a command like: `echo 'export PATH=/Users/john/Qt-5.15.2/bin:$PATH' >> ~/.zprofile`. Note that for this to take effect, you will either need to start a new shell, or source the `.zprofile` by calling `. ~/.zprofile`.

You should be done. You can test to make sure by running `qmake --version` - if it prints a QMake version, then you have a Qt SDK installation on your `$PATH`.

#### Building

You can build using the command line:

```sh
# Configure build.
cmake -B .build

# Start build.
cmake --build .build --parallel 8

# Install assets (You only need to do this once.)
sudo cmake --install .build

# Run build!
open ./.build/Client/PuyoVS.app
```

## Where Puyo VS keeps files

Puyo VS reads its shipped game data (`Data/`, `Language/` and the default background, puyo skin and sounds) from the install folder and never writes there. Everything that belongs to you goes in one data folder:

- Linux: `~/.local/share/PuyoVS`
- Windows: `%LOCALAPPDATA%\PuyoVS`
- Flatpak: `~/.var/app/io.github.logm1lo.PuyoVS/data/PuyoVS`

The data folder holds `Settings.json` and `User/` with your characters, backgrounds, puyo skins, sounds, music and playlists, replays (games against the computer go in `User/Replays/Offline`) and chat logs. On Linux it is readable by you only. Put new character packs in `User/Characters` there; the game looks in your folder first, then in the shipped data. File names in packs may differ in case (`Field.PNG` works for `field.png`).

**Portable mode**: if a `puyovs.conf` file sits next to the executable, the data folder is the executable's folder instead, as in older versions. `paths/assets` in that file points at the game data (relative to the executable). Add `portable = false` under `[paths]` to keep that game data but use the normal data folder.

**Older versions**: on the first start that uses the normal data folder, Puyo VS offers once to copy characters, backgrounds, puyo skins, sounds, music and replays from an older Puyo VS folder (on Linux it suggests `~/.local/share/puyovs` if that has a `User` folder). Settings are not copied. The old folder is left as it is. To import later, or again, use **Import from older Puyo VS...** in Settings, Customization; files you already have are never overwritten. The same button takes a character pack: unzip it first, then choose the folder that holds the character folders (or one character folder). Only the images, sounds and animation scripts in it are copied, to `User/Characters`.

**Windows install location**: `cmake --install` defaults to `%LOCALAPPDATA%\Programs\PuyoVS`, which needs no administrator rights and which other accounts cannot change.

## Hosting a private room

Press **Host room** on the login page to host a room from the game, or run `puyovs-server` on a computer that stays on. Friends join over TLS, without a public server:

```
printf 'a room password\n' > room.pass && chmod 600 room.pass
puyovs-server --password-file room.pass
```

It listens only on loopback, private LAN and VPN addresses (Tailscale, ZeroTier, WireGuard) unless you pass `--allow-public`, and prints one invite per address, such as `pvs://100.101.102.103#<64 hex digits>`. A guest pastes the invite into the server box, picks a name and types the room password. The part after `#` is the room's certificate fingerprint: the game refuses any server that presents another certificate. The key and certificate are kept in the data folder under `Server/`, so the invite stays the same between runs. See `puyovs-server --help` for the other options, and [docs/self-hosting.md](docs/self-hosting.md) for getting friends to the room (Tailscale and other VPNs), Windows and Linux firewall steps, and what the room protects.

Legacy servers such as bayoen.fr still use the old unencrypted protocol; use a password there that you use nowhere else.

## Source Organization

- Audiolib: An audio file loading, audio output and mixing library. Written by John Chadwick, but contains some vendored libraries.
- Audiotest: A small test program for Audiolib that plays an audio stream. Written by John Chadwick.
- Build: Folders where final builds are outputted to.
- Client: The Qt-based frontend. Written by John Chadwick.
- Contrib: Contributions that are included with the source distribution but not strictly part of the actual program right now.
- ENet: A vendored copy of the [ENet](http://enet.bespin.org/) networking library.
- Inputlib: An input library. Written by John Chadwick.
- Inputtest: A small test program for Inputlib that outputs input events to the terminal. Written by John Chadwick.
- JsonCpp: A vendored copy of [JsonCpp](https://github.com/open-source-parsers/jsoncpp).
- Puyolib: The core game logic of Puyo VS 2. Written by Hernan.
- PVS_Enet: Puyo VS-specific networking code, wrapping ENet. Written by Hernan.
- PvsServer: The private room server (room protocol, TLS host, invites) and the game's TLS client transport.
- Server: `puyovs-server`, the private room server on the command line.
- SDL: A vendored copy of [SDL](https://www.libsdl.org/).
- Test: The assets that are bundled with builds.
- VgmStream: A vendored copy of [VgmStream](https://vgmstream.org/).
- Zlib: A vendored copy of [Zlib](https://www.zlib.net/).
