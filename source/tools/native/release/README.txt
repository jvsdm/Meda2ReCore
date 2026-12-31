Meda2 ReCore {VERSION}
=====================

Medabots (Game Boy Advance) as a Windows and Linux program, built from the game's decompilation, with the content of
Medabots Expanded (328 Medabots). It is an unofficial fan project.

You need your own copy of the game. This package holds no part of it.


Starting
--------

1. Unzip the folder anywhere and run meda2recore.exe (on Linux, meda2recore).
2. The first time, choose your language and pick the .gba file of your Medabots cartridge: Rokusho or Metabee,
   USA or Europe. You can also drag the file onto the window. It is checked and set up once; after that the game
   starts straight away.
3. Optional: on the same screen, bring a save of Medabots Expanded (.sav). It goes to the first free save slot.
4. Optional: your own ROMs of Shingata Medarot and Medarot Navi (Japan, Kabuto or Kuwagata) add their Medabots
   and rulesets. Give them on the same screen, or later in OPTIONS, tab MODS.

If you made this copy on the setup page, the folder setup/ has your game ready: steps 2 and 3 are done, just run it. That
copy is yours alone: do not share it.

Saves, options and the prepared game are kept in %APPDATA%\Meda2 ReCore (on Linux, ~/.local/share/Meda2 ReCore).
To keep everything next to the program instead (on a USB stick, say), create an empty file named portable.txt next to it.


Playing
-------

Keyboard: arrows to move, Z = A, X = B, Enter = START, Backspace = SELECT, A = L, S = R.
Tab: fast forward while held. Keys 1 to 5: game speed. F11 or Alt+Enter: full screen.
Controllers work as they are plugged in. Keys, text, screen and sound are in OPTIONS (title screen, or the 5th
entry of the field menu).

Languages: English, Spanish, Brazilian Portuguese and Japanese.

Needs 64-bit Windows 10 or later, or 64-bit Linux on a PC (glibc 2.31 or later: Debian 11, Ubuntu 20.04, or newer).


Mods
----

New Medabots and rulesets can be added as plain files, without editing the game. The game comes with one mod
on, mods/example_ruleset (the EXAMPLE ruleset at NEW GAME); more samples are in mods_example/. How to make
your own: docs/wiki/Mods-Cookbook.md. The whole guide starts at docs/wiki/Home.md.
{ISSUES}

Credits
-------

- The decompilation of Medabots - Rokusho Version: rommer-gba contributors (MIT licence, LICENSE.txt).
- Medabots Expanded and this port: jvsdm.
- Thanks to Simon Tulling (STulling) for the Medabots Romhacking Toolkit.
- Fonts, button icons, SDL2, cJSON and Lua: see THIRD_PARTY.txt.

Medabots is a trademark of its owners. This project is not affiliated with them. Nintendo Switch, Xbox and
PlayStation are trademarks of their owners.


AI disclaimer
-------------

AI disclaimer: this project was made with heavy AI use. Most of the code, the reverse engineering of the game, the
expansion built on the game's decompilation and some of the testing were done by an AI assistant, directed and
reviewed by jvsdm.

No art was made with AI. Some of the dialog was translated or inserted using AI.

If that is a deal-breaker for you, this release is not for you, and that's fine. Take inspiration on what makes
sense for you and build something fully human.
