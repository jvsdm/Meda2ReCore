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

The build is described in [NATIVE.md](NATIVE.md) (PC) and [INSTALL.md](INSTALL.md) (the GBA ROM). The files listed
above are built from map data extracted from your own ROM. That extraction is not in this copy yet, so
this source does not build on its own. You can read, check and change all of the code. To play, use the
[release](https://github.com/jvsdm/Meda2ReCore/releases/latest), which prepares the game from your ROM.

## Licence

MIT for the reconstructed code and the tools (see [LICENSE](LICENSE) and [LEGAL.md](LEGAL.md)). The game's code,
graphics, sound, text and data stay their owners'. Third-party code is listed in LEGAL.md.
