# Getting started

## What you need

- 64-bit Windows 10 or later, or 64-bit Linux on a PC (Debian 11, Ubuntu 20.04, or newer).
- Your own ROM of Medabots for the GBA: **Rokusho or Metabee, USA or Europe** (.gba).
- Optional: your own ROM of **Shingata Medarot** and of **Medarot Navi** (Japan, Kabuto or Kuwagata). They add
  their Medabots to the game. See [The packs](#the-packs-shingata-and-navi).

## The quick way: the setup page

[The setup page](https://jvsdm.github.io/Meda2ReCore/) makes your copy ready to play, in the browser: choose your
computer, the language, your Medabots ROM and, if you have one, a save of Medabots Expanded. Your ROM stays on your
device. Unzip what you download, run the game, and it starts straight away. That copy has your game inside: do not
share it.

To set the game up by hand instead, take the package from the
[releases](https://github.com/jvsdm/Meda2ReCore/releases) and follow the first run below.

## First run

1. Unzip the folder anywhere and run `meda2recore.exe` (on Linux, unpack the `.tar.gz` and run `./meda2recore`).
2. Choose your language.
3. Choose your Medabots ROM with **CHOOSE ROM**, or drag the .gba file onto the window. The game checks it and
   prepares itself. This happens once: after that the game starts straight away.
4. Optional: **SHINGATA** and **NAVI** take those ROMs now. You can also add them later.
5. Optional: **IMPORT SAVE** takes a save of Medabots Expanded (.sav). It goes to the first free slot.
6. **PLAY**.

The screen works with the keyboard, a controller and the mouse.

## The packs: Shingata and Navi

The Medabots of Shingata Medarot and of Medarot Navi come from those games. They are never in the download, so
the game builds them from your own ROMs:

- On the first run: the **SHINGATA** and **NAVI** buttons.
- Later: title screen, **OPTIONS**, tab **MODS**. A pack shows **NOT ADDED** until you give its ROM; press A to
  choose it.

Once added, a pack is **ON** or **OFF** (A, left or right on its row, from the title screen only). The change works
from the next start. With a pack off or not added:

- its Medabots do not appear;
- the SHINGATA or NAVI ruleset cannot be chosen at NEW GAME;
- a save made with that ruleset waits, locked, until the pack is back.

Inside a game, the pack rows do not change: a game's ruleset decides which packs it uses.

## Where your data goes

Saves, options and the prepared game are kept in `%APPDATA%\Meda2 ReCore` (on Linux, `~/.local/share/Meda2 ReCore`). To keep everything next to
`meda2recore.exe` instead (on a USB stick, for example), create an empty file named `portable.txt` next to it.

The game asks for the ROM again only when:

- the data folder changes (for example, `portable.txt` was added or removed);
- a new version of Meda2 ReCore changes the game. It asks once; your saves still work.

## Next

- [Playing](Playing.md): keys and options.
- [Rulesets](Rulesets.md): what to pick at NEW GAME.
