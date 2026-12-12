# Maintainer: logm1lo <55241926+logm1lo@users.noreply.github.com>
# PuyoVS, the maintained fork (https://github.com/logm1lo/puyovs).
# The game links the system's Qt, OpenSSL, SDL2, libvorbis and zlib, so Arch's security updates
# apply to them. Only ENet is built from the pinned submodule.
#
# This copy can't hold a checksum of the tag it is part of, so it says SKIP for puyovs. The copy
# published to the AUR gets the real one after the tag is pushed (packaging/arch/make-aur.sh; pacman
# 6.1 checksums git sources), so a tag moved later no longer matches.

pkgname=puyovs
pkgver=32.2.0
pkgrel=1
pkgdesc='Falling-block puzzle game with online play and private rooms (security-maintained fork)'
arch=('x86_64')
url='https://github.com/logm1lo/puyovs'
license=('GPL-3.0-or-later')
depends=('qt6-base' 'qtkeychain-qt6' 'openssl' 'sdl2' 'libvorbis' 'zlib' 'jsoncpp' 'libglvnd'
         'hicolor-icon-theme' 'libstdc++' 'libgcc' 'glibc')
makedepends=('cmake' 'ninja' 'git' 'glm' 'libspng' 'sdl2_ttf' 'libogg')
source=("puyovs::git+https://github.com/logm1lo/puyovs.git#tag=v${pkgver}"
        'enet::git+https://github.com/lsalzman/enet.git#commit=5a9c537fd464b3c6d3c55e1d3bd47588faf71b42')
sha256sums=('SKIP'
            'SKIP')

prepare() {
    cd puyovs
    git submodule init ThirdParty/enet/enet
    git config submodule.ThirdParty/enet/enet.url "$srcdir/enet"
    git -c protocol.file.allow=always submodule update ThirdParty/enet/enet
}

build() {
    cmake -B build -S puyovs -G Ninja \
        -DCMAKE_BUILD_TYPE=None \
        -DCMAKE_INSTALL_PREFIX=/usr \
        -Wno-dev
    cmake --build build
}

check() {
    QT_QPA_PLATFORM=offscreen SDL_AUDIODRIVER=dummy \
        ctest --test-dir build --output-on-failure -E jsoncpp
}

package() {
    DESTDIR="$pkgdir" cmake --install build
}
