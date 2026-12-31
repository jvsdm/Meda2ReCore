#!/bin/sh
# Makes the Linux build machine's parts (run once, as root, on a Debian 13 amd64; ours is a virtual machine):
#   clang, lld             the compiler, this system's
#   /srv/recore            a Debian 11 (glibc 2.31): what the game is built against, so it runs there and on anything newer
#   /srv/recore/opt/sdl2   SDL2, that loads X11, Wayland, PulseAudio, ALSA... only if the player has them
# Usage: setup.sh SDL2-2.32.10.tar.gz
set -eu
SDL_TAR=$(realpath "$1")
R=/srv/recore
export DEBIAN_FRONTEND=noninteractive
apt-get update -q
apt-get install -y -q debootstrap clang lld python3 binutils
if [ ! -e $R/.ready ]; then
    M=http://deb.debian.org/debian
    wget -q --spider $M/dists/bullseye/Release || M=http://archive.debian.org/debian
    debootstrap --arch=amd64 --variant=buildd bullseye $R $M
    chroot $R apt-get install -y --no-install-recommends pkg-config \
        libx11-dev libxext-dev libxcursor-dev libxi-dev libxrandr-dev libxss-dev libxfixes-dev libxkbcommon-dev \
        libwayland-dev wayland-protocols libegl1-mesa-dev libgl1-mesa-dev libgles2-mesa-dev libdrm-dev libgbm-dev \
        libasound2-dev libpulse-dev libudev-dev libdbus-1-dev
    # its libraries' absolute links would lead the linker to this system's: made relative
    find $R/usr/lib $R/lib/x86_64-linux-gnu $R/lib64/ -type l -lname '/*' | while read -r l; do
        ln -sfr "$R$(readlink "$l")" "$l"
    done
    touch $R/.ready
fi
if [ ! -e $R/opt/sdl2/lib/libSDL2-2.0.so.0 ]; then
    rm -rf $R/tmp/sdl && mkdir -p $R/tmp/sdl
    tar xzf "$SDL_TAR" -C $R/tmp/sdl --strip-components=1
    chroot $R sh -ec 'cd /tmp/sdl && ./configure --prefix=/opt/sdl2 --disable-static --disable-rpath \
        --enable-x11-shared --enable-wayland-shared --enable-pulseaudio-shared --enable-alsa-shared \
        --disable-video-kmsdrm --disable-sndio --disable-jack --disable-esd --disable-arts --disable-nas > /tmp/sdl.log 2>&1 &&
        make -j"$(nproc)" >> /tmp/sdl.log 2>&1 && make install >> /tmp/sdl.log 2>&1 && strip /opt/sdl2/lib/libSDL2-2.0.so.0'
    rm -rf $R/tmp/sdl
fi
ls -l $R/opt/sdl2/lib
