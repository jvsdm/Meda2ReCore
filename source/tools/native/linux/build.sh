#!/bin/sh
# Builds the Linux version on setup.sh's machine: build.sh SOURCE KIT
# SOURCE: this repository's tree; KIT: tools/native/build_kit.py's folder, made on Windows. The result is in
# SOURCE/build_native (medabots, lib/, funcs.txt, native.txt, patches/, packs/).
set -eu
S=$(realpath "$1") K=$(realpath "$2") R=/srv/recore
MEDABOTS_SYSROOT=$R MEDABOTS_SDL2=$R/opt/sdl2 python3 "$S/tools/native/build.py" --kit "$K"
mkdir -p "$S/build_native/lib"
cp $R/opt/sdl2/lib/libSDL2-2.0.so.0 "$S/build_native/lib/"
