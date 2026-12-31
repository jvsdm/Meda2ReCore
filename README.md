<p align="center"><img src="docs/img/logo.png" alt="Meda2 ReCore logo" width="200"></p>

# Meda2 ReCore

## What this is

Meda2 ReCore is Medabots for the Game Boy Advance as a native PC game. It is built from the game's decompilation,
with some of the content of [Medabots Expanded](https://github.com/jvsdm/medabots-expansion). The game runs as it
does on the GBA, so it plays the same, and adds some optional QoL features: HD text, widescreen, fast forward,
multiple save slots and mods.

The project does not include a ROM and does not emulate the GBA. The game's data and graphics come from ROMs you
supply. Your ROM is checked once, on the first run, and the game is prepared from it. Later runs start straight
away.

[AI use disclosure](#ai-use-disclosure) · [Leia em português](LEIAME.md)

## Quick start

**The easy way:** open the [setup page](https://jvsdm.github.io/Meda2ReCore/), give it your ROM and download the game
ready to play. It runs in your browser and your ROM stays on your device.

**By hand:**

1. Download the game from the [releases](https://github.com/jvsdm/Meda2ReCore/releases) and unpack it anywhere:
   `meda2recore-<version>-win64.zip` for Windows, `meda2recore-<version>-linux64.tar.gz` for Linux (64-bit PC). Both
   start with 1.1-beta-2; 1.0 is Windows only (`win32.zip`).
2. Run `meda2recore.exe` (on Linux, `./meda2recore`).
3. Choose your language and your ROM, or drop the `.gba` file onto the window.
4. Optional: give your Shingata Medarot and Medarot Navi ROMs to add their Medabots.
5. Optional: bring a save of Medabots Expanded.

Only the ROMs below are accepted. The importer checks each one before preparing anything.

| Game | Region | SHA-1 |
| --- | --- | --- |
| Medabots: Rokusho Version | USA | `c4572428ea97b302f699a3b4eba2a1f0e87c1c9c` |
| Medabots: Metabee Version | USA | `ca185b65ab50ef89a10c8db00d9cd76626b81610` |
| Medabots: Rokusho Version | Europe | `fc44b80f3e71effc33d8e05a74888cb885c32eb0` |
| Medabots: Rokusho Version | Europe (other dump) | `7840df2e2dc61de1490725c1b44d4e90131c7d18` |
| Medabots: Metabee Version | Europe | `74b72bfff8bdd668069d73263d73419f23781646` |

Optional packs (Japan). Each one adds its Medabots and its ruleset:

| Game | Version | SHA-1 |
| --- | --- | --- |
| Shingata Medarot | Kabuto | `c14e7612698342ccd495e4aef764d4083c5a4765` |
| Shingata Medarot | Kuwagata | `573e980dffdee50d53b6f2a79d1db2d650731558` |
| Medarot Navi | Kabuto | `3135545e02fa5557dda0976165cf5c7f3c0b6f8e` |
| Medarot Navi | Kuwagata | `de8de6734f0f990832988ea133fa05241946800e` |

**Windows Defender** can flag an unsigned exe it has not seen before. Every release publishes `SHA256SUMS.txt`
so you can check your download, and you can check a flagged file on [VirusTotal](https://www.virustotal.com).

## Controls

| Action | Keyboard | Controller |
| --- | --- | --- |
| Move | Arrow keys | D-pad / left stick |
| A | Z | A |
| B | X | B |
| L / R | A / S | L / R |
| Start | Enter | Start |
| Select | Backspace | Back / Select |

Rebind them in-game under **OPTIONS > CONTROLS**.

| Key | What it does |
| --- | --- |
| `Tab` | Fast forward while held |
| `1` to `5` | Game speed (controller: ZR faster, ZL slower) |
| `F11` / `Alt+Enter` | Full screen |

## Features

- **Text**: the game's own text (GBA), or the text redrawn at the window's size (HD).
- **Widescreen** on the field map.
- **Six save slots**, each with its own ruleset and a picture of where you saved.
- **Rulesets**: KABUTO, KUWAGATA, 2CORE, SHINGATA, NAVI, Expanded, and NEW GAME+ from a finished save.
- **Languages**: English, Spanish, Brazilian Portuguese and Japanese, changed at once.
- **Mods** as plain JSON files: new Medabots and new rulesets, with no ROM editing.
- **Portable mode**: an empty `portable.txt` next to the exe keeps everything in its folder.

## Meda2Studio

The optional editor for making mods: maps, events and dialogue, Medabots, Medals, battles, shops, music, moves and
rulesets. Download `meda2studio-<version>-win-x64.zip` from the same release as the game.

Meda2Studio and Meda2 ReCore always go together. Take both from the same release and unzip them in the same place.
The Studio lands in `meda2recore-<version>\studio` and finds the game in the folder above. If they are from
different releases, the Studio says so and Play stays off. Windows 10 or later, 64-bit.

## Documentation

The guide is in [docs/wiki](docs/wiki/Home.md):

- [Getting started](docs/wiki/Getting-Started.md): the first run, the ROMs, the Shingata and Navi packs
- [Playing](docs/wiki/Playing.md): keys and every option
- [Rulesets](docs/wiki/Rulesets.md): what to pick at NEW GAME
- [Saves](docs/wiki/Saves.md): slots, Expanded saves, mGBA
- [Mods cookbook](docs/wiki/Mods-Cookbook.md): your first ruleset and your first Medabot, step by step
- [Mods reference](docs/MODS.md): every field of a mod
- [Battle mechanics](docs/BATTLE_MECHANICS.md): how the game calculates hits, damage, speed and the rest
- [Troubleshooting](docs/wiki/Troubleshooting.md)

## Modding

A mod is a folder in `mods/` with a `manifest.json`. The download comes with one turned on,
`mods/example_ruleset`, which adds the EXAMPLE ruleset (2CORE plus two extra Medabots). More samples
are in `mods_example/`. Start with the [Mods cookbook](docs/wiki/Mods-Cookbook.md).

## Source code

The source code is in [`source/`](source/SOURCE.md): the decompilation, the PC port and its tools. It holds
no part of the game: the maps and graphics are read from your ROM. You can build the game yourself from it (see
SOURCE.md). Meda2Studio's source is in [`studio/`](studio/SOURCE.md).

## Bugs

[Open an issue](https://github.com/jvsdm/Meda2ReCore/issues/new). Say what you did, what you expected and what
happened, which ROM you use, which ruleset, and which packs and mods are on.

## Legal

This repository and the download contain no ROM and no part of one. Medabots is a trademark of its owners. This
project is not affiliated with them. Nintendo Switch, Xbox and PlayStation are trademarks of their owners. See
[LICENSE](LICENSE).

## Special thanks

- The [rommer-gba](https://github.com/rommerhacks/rommer-gba) contributors, for the decompilation of Medabots:
  Rokusho Version (MIT licence).
- Simon Tulling (STulling), for the Medabots Romhacking Toolkit.
- [pret](https://github.com/pret), whose decompilation layout and tooling this project follows.
- Fonts, button icons, SDL2, cJSON and Lua: see [THIRD_PARTY.txt](THIRD_PARTY.txt).

## AI use disclosure

This project was made with heavy AI use. Most of the code, the reverse engineering of the game, the expansion
built on the game's decompilation and some of the testing were done by an AI assistant, directed and reviewed by
jvsdm.

No art was made with AI. Some of the dialog was translated or inserted using AI.

If that is a deal-breaker for you, this release is not for you, and that's fine. Take inspiration on what makes
sense for you and build something fully human.

## Support

If you want to support the project, you can do it on Ko-fi. It is never required.

[![ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/J2X82BDCEW)
