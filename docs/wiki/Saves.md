# Saves

## Slots

There are six slots. Each keeps its own game, its own ruleset and a picture of where you saved.

- **CONTINUE** loads a slot.
- **NEW GAME** starts in a slot. A slot that already has a game asks before it is replaced; the old game stays
  until the new one is saved.
- A NEW GAME+ save shows a star in its bar.

The files are in the data folder (`%APPDATA%\Meda2 ReCore\saves`, or next to the exe with `portable.txt`):
`slot01.sav` to `slot06.sav`, with the slot's picture and details beside each.

## Bringing a Medabots Expanded save

Use **IMPORT SAVE** on the first-run screen. The save goes to the first free slot. An 8 KB Expanded save is
converted to the PC's 64 KB save; the old file is kept as `.8k`.

## Mods and saves

A save keeps which mod Medabot is in which place. A mod that is turned off or removed keeps its places and its
parts in the save: they are hidden until the mod comes back. Mods play only in CUSTOM and in mods' own rulesets,
so in a save of the game's six rulesets mod parts stay hidden. Details: [Mods reference](../MODS.md#saves).

## Back to mGBA

The repository has `tools/native/save_to_8k.py`, which turns a PC save back into an 8 KB save. Mod parts are
dropped there.
