# Meda2 ReCore: source code

This folder is the source code of Meda2 ReCore 1.0 and later: the game's decompilation, the PC port and its tools.

## What is here

| Folder | What it is |
| --- | --- |
| `src/`, `include/`, `asm/` | The game's code, reconstructed as C from the GBA game (the decompilation) |
| `platform/pc/` | The PC port: SDL2 video, sound and input, HD text, widescreen, saves, mods (JSON and Lua), the 3D field view |
| `tools/native/` | The PC build and its tests (`tools/native/tests/`) |
| `tools/scripts/`, `config/` | Decompilation tools and tables of names |
| `docs/` | Mods reference, wiki, systems notes |
| `mods_example/` | Example mods |

## What is left out, and why

Nothing of the game itself is published here, only code. These files come from the ROM, so they are not in this
copy:

- `graphics/maps/`: the area graphics;
- `asm/maps_area_data.s`, `asm/maps_npc_data.s`: the maps and the NPCs as bytes.

`.incbin "baserom.gba"` lines read the rest of the game's data from your own ROM at build time.

## Building

You can build the exe yourself from this source and play it with your own ROM, as you would the release.

### 1. What you need (Windows)

- [w64devkit](https://github.com/skeeto/w64devkit/releases) **x86** (the 32-bit one, 2.x): the GCC that builds the exe
- [SDL2](https://github.com/libsdl-org/SDL/releases) **2.32** development package for MinGW (`SDL2-devel-2.32.x-mingw.zip`)
- Python 3
- the **source build kit** of this source: `meda2recore-source-kit-<version>.zip`, attached to the release of
  that version on the [releases](https://github.com/jvsdm/Meda2ReCore/releases) page (this source: 1.1-beta-1)

Tell the build where the tools are, if they are not in `D:/build-tools`:

```
set MEDABOTS_NATIVE_CC=C:\path\to\w64devkit-x86\bin
set MEDABOTS_SDL2=C:\path\to\SDL2-2.32.x\i686-w64-mingw32
```

### 2. Build

Unzip the kit anywhere, then from this folder:

```
py -3 tools/native/build.py --kit C:\path\to\meda2recore-kit
```

It compiles every file of `src/` and `platform/pc/` and writes `build_native/medabots.exe`, with `SDL2.dll`,
`funcs.txt`, `patches/` and `packs/` next to it. It takes a few minutes.

### 3. Play

Run `build_native/medabots.exe`. On the first run it asks for your ROM (Medabots - Rokusho or Metabee, USA or
Europe), checks it and prepares the game from it, as the release does. Saves stay next to the exe.

### What the kit is

The kit (`tools/native/build_kit.py` makes it) holds what the full build makes from the game and the translations,
the same things the release's exe already carries inside it: the screens' and the game's text in each language as
C files, the GBA build's symbol addresses (names and numbers, no bytes), the `-D` options, and the patches and Shingata
/ Navi recipes of the release. It holds no ROM, no game image and no save. Its `KIT.txt` says which commit it
is for. A change to the C needs no new kit; a change to the game's data, text or translations does.

The full build, which also makes the GBA image and the kit, is in [NATIVE.md](NATIVE.md). It needs the map data
extracted from the ROM, which this copy leaves out.

## Licence

MIT for the reconstructed code and the tools (see [LICENSE](LICENSE) and [LEGAL.md](LEGAL.md)). The game's code,
graphics, sound, text and data stay their owners'. Third-party code is listed in LEGAL.md.
