# Troubleshooting

**The game says my ROM is not accepted.**
Only Medabots Rokusho or Metabee, USA or Europe, unmodified, are accepted. A ROM that was patched (a translation,
the Expanded) is refused: use a clean dump of your cartridge.

**It asks for the ROM every time.**
The data folder is changing between runs. Check that `portable.txt` was not added or removed, and that the game
can write to `%APPDATA%\Meda2 ReCore`, on Linux `~/.local/share/Meda2 ReCore` (or to its own folder, with `portable.txt`).

**It asked for the ROM again after an update.**
Normal: a new version that changes the game prepares it once more. Your saves are kept.

**The SHINGATA or NAVI ruleset is grey.**
That pack is not added, or it is OFF. Title screen, OPTIONS, MODS. See
[Getting started](Getting-Started.md#the-packs-shingata-and-navi).

**A save in CONTINUE is grey.**
It was made with a ruleset whose pack or mod is now missing or off. Turn it back on and start the game again.

**My mod does not show up.**
- It must be a folder inside `mods/` with a `manifest.json` in it (not a zip, and not one folder deeper).
- Look at Options, MODS: a grey row has the reason in the message box.
- Run `meda2recore.exe --mod-check mods/<folder>`.

**I turned a mod or pack on and nothing changed.**
Mods and packs change from the next start. Close the game and open it again.

**The dialogue font and size options do nothing.**
They only work with Options, SCREEN, Text: HD.

**Some text looks blurry or the picture has uneven pixels.**
Options, SCREEN, Picture: INTEGER keeps every pixel the same size.

**Reporting a bug**
Say what you did, what you expected and what happened, with a screenshot if you can. Say which ROM you use
(Rokusho or Metabee, USA or Europe), which ruleset, and which packs and mods are on.
