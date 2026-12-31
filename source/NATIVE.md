# Medabots on PC (native build) — test

The decompiled C of Medabots: Rokusho Version runs as a 64-bit program on Windows and Linux, with a small layer
(`platform/pc/`) standing in for the GBA hardware. It is not an emulator: the game's own C is compiled for the PC.

Status: test. It plays through the intro, title screen and menu into the first field scene, loads a save from
the original game and runs a Robattle from start to end (intro, team select, command ring, Medaforce, close-ups), at about
390 frames a second uncapped, with sound. Mosaic is not drawn.

## How it works

- **Same addresses as the GBA.** EWRAM, IWRAM, I/O, palette, VRAM, OAM and the ROM are mapped at the GBA's own
  addresses (`port_mem.c`). The fixed addresses of `symbols.ld` and the pointers inside the ROM data work unchanged.
  Windows maps files of its own at 0x02000000 before `main`, so the program starts a suspended copy of itself and
  reserves those areas in it first.
- **The ROM is loaded as data.** It is the GBA build of this same tree, so every data symbol the C does not define
  (the `.s` files under data/, graphics/, sound/ and the maps) is linked to its address in the GBA ELF
  (`build_native/defsyms.s`).
- **64 bits, 4-byte pointers in the data.** The game's structs and the ROM hold the GBA's 4-byte addresses, so every
  pointer kept in memory is written `Type *PTR32 name` (`include/ptr32.h`; Clang's `__ptr32`), and the program, its
  heap and its stack stay below 2 GB. Locals and parameters are plain pointers. A `**` whose target is a stored
  pointer is `Type *PTR32 *`; the build stops where two of a file's declarations disagree, but not where two files'
  do: a prototype must be the definition's. `tools/native/ptr32_ir.py` corrects the compiler's intermediate code:
  32-bit indexes wrap as on the GBA (`list[i - 1]` with i = 0), and the tables and calls Clang gets wrong.
- **Calls into the ROM.** Function pointers kept in the ROM data still hold GBA addresses. The ROM cannot run as
  x86 code, so such a call faults; the fault handler finds the native function in `funcs.txt` and resumes there.
- **One frame.** `VBlankIntrWait` (`port_main.c`) runs the VBlank interrupt, then the 160 lines with their
  HBlank interrupts and DMA, draws them with a software PPU (`port_ppu.c`), shows the picture and reads the keys.
- **Sound** (`port_audio.c`). The PSG channels 1-4 and the two Direct Sound channels, mixed at 48 kHz once a
  frame after the VBlank handler. Timer 0 / 1 overflows take bytes from FIFO A / B; when a FIFO is half empty the
  sound DMA refills it and calls the game's DMA interrupt (dma1_irq_sound / dma2_irq_sound), as on the GBA. With a
  sound card the frames are paced by its clock.
- **Save.** 8 KB EEPROM image in a `.sav` file, same layout as an emulator's (mGBA: each 8-byte block in the
  order the chip sends the bits), so saves move both ways.
- **No game data in the package** (`port_import.c`), in the style of gen1recomp. On first boot the player picks
  the `.gba` of a cartridge they own. The CRC32 is checked. `patches/medabots.bps` turns Medabots - Rokusho (USA)
  into this build's game image; the other patches turn Rokusho (Europe, also the GBATemp release) and Metabee
  (USA, Europe) into Rokusho (USA) first. The result is checked, written to the private cache `game.bin`, and the
  ROM is released. Later launches read only the cache. Any other file is refused with a message.
  The cache and `medabots.sav` live in `%APPDATA%/Medabots/Medabots Native/`, or next to the exe when
  `portable.txt` is there (the dev build writes one).

Changes to the shared C are small and under `#ifdef PORTABLE`: the register pins (`asm("rN")`), the DMA hook
(`DMA_KICK`), sound_driver.c's nested functions (GCC only) as plain ones and two sound hooks in sound_driver.c (`PORT_SOUND_FIFO_PRELOAD`, `PORT_SOUND_WAVE_LOADED`).

## Build (Windows)

Needs the toolchain of `../Medabots` (w64devkit + arm-gcc, for the GBA ROM), `baserom.gba` and `tools/agbcc` as in
INSTALL.md, plus:

- `D:/build-tools/llvm-mingw-x86_64` ([llvm-mingw](https://github.com/mstorsjo/llvm-mingw) msvcrt x86_64, Clang 23.1) or
  its `bin` folder in env `MEDABOTS_NATIVE_CC`
- `D:/build-tools/SDL2-2.32.10` (SDL2 MinGW development package) or env `MEDABOTS_SDL2`

```
py -3.12 tools/native/build.py           # GBA ROM, then build_native/medabots.exe
py -3.12 tools/native/build.py --no-rom  # reuse the GBA build
```

The build also writes `build_native/patches/` (medabots.bps is rebuilt when the image changes; it needs the
Rokusho (USA) ROM, found by `../Medabots/tools/roms.py`).

### Linux

Built on Linux from this source and the kit (`tools/native/build_kit.py` on Windows: the GBA side and the
translations), with Clang and lld. `tools/native/linux/setup.sh` prepares a Debian 13 machine once, with a Debian 11
to build against (glibc 2.31, so it runs there and on anything newer) and its SDL2; `tools/native/linux/build.sh SOURCE KIT`
builds. `platform/pc/port_os_linux.c` is what differs from Windows (`port_os.h`): memory, faults, the file picker
(zenity or kdialog).

The tests run there too (`python3 tools/native/tests/run_all.py`, with python3-opencv, python3-pil and ffmpeg), from a
desktop session: with no screen SDL draws in software, which rounds the 3D field's corners to whole pixels (on Windows
too), and `test_voxel_join` fails. `test_struct_layout` (it checks both systems) and `test_save_convert` need Windows.

### Expanded build (the full bot list)

The tree generator copies this tree and turns the Expanded options on (`-DNUM_MEDABOTS=328`, `EXP_*` in the
Makefile's CPPFLAGS; build.py passes those `-D` flags to the PC compiler too):

```
# a clean copy of this tree first (git archive HEAD + baserom.gba + tools/agbcc; decomp_build copies build_native/
# and preview/out/ too)
py -3.12 ../Medabots/tools/decomp_build.py --dst ../Medabots/build/scratch/native_exp --keep-all --src <clean copy> --version-rulesets
# with mod slots (docs/MODS.md): the image reserves bot rows up to 2000, Tinpet 2000/2001 = the big save's ids
py -3.12 ../Medabots/tools/decomp_build.py --dst ../Medabots/build/scratch/native_mods --keep-all --src <clean copy> --version-rulesets --big-save --mod-slots max
cd ../Medabots/build/scratch/native_exp
set MEDABOTS_DIR=D:\claude-brain\Medabots
py -3.12 tools/native/build.py --no-rom
```

`--mod-slots K|max` puts K empty rows (zero stats, blank name, Tinpet graphics) between the game's bots and the
Tinpet in every per-bot and per-part table, passes `-DNUM_GAME_MEDABOTS=<game bots>` and writes
`build_native/mod_tables.json` (symbol, row bytes, rows of each table). `tools/native/tests/run_all.py <tree>` checks
it (`test_capacity.py`).

`--version-rulesets` adds the KUWAGATA / KABUTO map scripts at the end of the image and writes
`rulesets_version.json` (Metabee encounter areas, shop slots back to the original) for `tools/native/rulesets.py`;
no ROM besides the base one: KABUTO's scripts and encounter areas are in `../Medabots/data/events_metabee`.

The save is the Expanded one (u16 part ids, 0x1FC4 B for 328 bots); `../Medabots/tools/save_convert.py` moves an
Expanded save between bot lists.

### Layout that must match agbcc

ROM data and the save are read through the C structs, so the PC layout must be the GBA one:

- `-mno-ms-bitfields`: MinGW's default (MS) layout starts a new unit when a bitfield's type changes
  (`struct SpriteTileRef`: `u8 node : 6` then `u32` fields is 8 bytes instead of 4, and every Navi sprite flag is
  read from the wrong word).
- `AGB_STRUCT` (include/structs.h): agbcc rounds every struct up to a multiple of 4. Structs that hold
  `medapart_id_t` (u16 in the Expanded build) get odd sizes on x86 (`TeamSlot` 14, `BattlePart` 26), so they are
  aligned to 4 in the PC build.

A fault prints the address, the native function and the callers (frame pointers) on stderr.

The intro and the title screen (Expanded build, to frame 4500: both versions' intros, then the title) were checked
against mGBA, 75 points: same pixels but for the title's blink and band scroll phase. The port starts with BG2 / BG3
PA = PD = 0x100, as the BIOS leaves them (the title never writes BG2PD); a write to BGxX / BGxY reloads only that
axis of the internal reference point.

Functions that end without a return (the GBA caller reads whatever r0 holds) return that r0 value on PC, under
#ifdef PORTABLE. To list them: compile src/ with `-O2 -Wreturn-type` (without -w; both the vanilla and the Expanded
-D flags) and check each one against the GBA disassembly. The first one found: the build screen opened the Medal
details by itself (medabot_detail_check_row_select). EWRAM is mapped twice (0x02000000 and
its mirror at 0x02040000, one shared section): the shop and item lists are written through the mirror.

### Text at the window's resolution (PC only)

The game's text is tiles: the message window composes each glyph into 8x16 tiles, and the screens' hints ("SELECT
MEDAL WITH CURSOR") are tile art. In the PC build both can be drawn as text over the upscaled picture, at the
window's resolution, as the Battle Network Legacy Collection does: the game still runs at 240x160, only the text is
sharp. The ROM does not change.

- `tools/native/ui_text.py` bakes glyph atlases from TTFs into `build_native/ui_text.c` (font pixels and tile
  numbers only): font 0 for the screens' lines, fonts 1 / 2 for the message window's normal and alternate font (all
  128 text codes; the alternate one is the family's italic file when there is one, else slanted).
- Messages (src/text/message.c, under #ifdef PORTABLE through macros that are the old code on the GBA): every printed
  glyph is reported (line, pen x, code, font) and the window gets blank tiles. `port_text.c` finds the window's text
  tiles on BG0 each frame and draws the glyphs there, so the typing, pages, portraits and closing follow the game.
  The game still wraps by its own font's widths; a line wider in the TTF is narrowed to fit the 208 pixels.
- Screens' labels and hints: the game calls `port_ui_text(screen)` after loading the screen's BGs; the labels' pixels
  are erased in VRAM (rectangles measured on the screen's tiles, by palette; the art around them stays) and the lines
  are drawn while the screen is up, each on its own BG (light text gets a dark outline, for busy backgrounds). Done:
  Medawatch; Medabots and a Medabot's build screen; the Medals list and its Ability, Medaforce, Rotation and Skill
  pages; the Medaparts list and a Medapart's page; the Robattle status screen ("SIDE CHANGE"). Kept as art: "Lv.",
  "NEXT Lv.", the digits, the Medawatch's menu words, the Medaparts list's page names (HEAD...) and the gradient
  headers (CONSUMPTION / MF, MEDAPART NAME / POS / SEX, ARMOR, ARMOR / RATE OF SUCCESS / POWER / AMOUNT OF USES,
  ROBATTLE FIELD).
- Lines in the art's style (`grad` in SCREENS): the fill in the art's rows of palette colours from the capitals' top
  to the baseline, a rim (12 copies round a 0.75 px circle) and a drop shadow, all live palette colours. The titles
  (MEDALS, MEDABOTS, MEDAPARTS and the medal pages' names: `title_*` / `page_*`, 9 rows 3 2 1 1 1 1 1 2 3, rim 15,
  shadow 13 one pixel right and down, slanted 0.25) and the skill labels (top 3 rows ink - 1, bottom 2 ink).
  `--ui-titles art` keeps the titles as the game's art, or the translation's edited art.
  A translation whose art moves a box the game writes sprite text into sets the shift in its `ui_text.txt`
  (`medaforce_value_x = 7`: the Medaforce value 7 px to the right, as the pt-BR art moved that box; `sprite_shift`
  in the screen; `<line>_center = x` centres a word in a box the art moved). Screens whose art the translation did
  not edit keep the game's English, so no screen mixes the two. `--lang en-US` is the game's English with only
  those layout fixes (Medaforce box from the pt-BR art). Cells of an edit that show one tile with different contents
  get tiles of their own. The + of START sits at START's right end, by the dots.
- The sprite font (names, part and skill names, numbers: src/engine/sprites.c `render_text_*`, one 8x8 sprite a
  character): build_sprite_oam hands those glyphs to `port_text.c` instead of making OAM entries; the strings the
  render functions laid out are drawn again whole in the message font, keeping the game's alignment (left / centre /
  right) and following the sprites' moves. Everywhere at once: menus, Robattle, shops. Light text gets the outline.
- Yes / No (src/text/choice_menu.c): the label tiles get the window's background and each word is tied to its first
  tile, found on BG0 every frame, so it follows the game's slide-in; drawn in the message font, like the window's text.
- Button icons (`--ui-icons <folder>`): the GBA's button icons become Switch ones, drawn the same way (the GBA icon's
  tiles blanked, the icon tied to its first tile and centred on where the GBA one was). START -> +, SELECT -> -,
  the D-pad -> the Switch's, the rest the same; on every screen listed above. The icons are rasterized from the SVGs
  of the set at build time (PyMuPDF), style Solid Duo / Dark theme.
- Robattle: the MF gauge's and the armour panel's numbers (gMedaforceGaugeTiles at BG1 tiles 0x220 / 0x330, screens
  `robattle` / `armor_panel`, also in the close-ups) at the window's resolution, hidden by the BGs in front; the
  Status screen's L / R cloud is the pad's button; the pre-battle "START ··· RUBBEROBO MEDAL" sprite (frame 0x700)
  has its capsule and words erased in its tiles (`obj_art` / `obj_erase`) and the button and words drawn on it
  (`port_sprite_frame` reports where it is). The team pick's LEADER / PARTNER labels come from the translation's
  `telas/TeamRoles/{leader,partner1,partner2}.png` (32x16 each; es from the Spanish ROM: JEFE, COMPA-ÑERO).
- Sprite-font strings put back from a copy (the Robattle after its Status screen) are rebuilt from the sprites
  shown when the strings kept no longer match them.
- Text follows its BG: hidden when the BG is off or shows something else, moved by its scroll, coloured from the live
  palette (message dimming, palette fades) and by the brightness fade.

```
set F=Medabots-Translation/assets/fonts/noto-sans/NotoSans[wdth,wght].ttf
py -3.12 tools/native/build.py --ui-font "%F%@400,96" --ui-msg-font "%F%@300,75"
```

Fonts (Google Fonts, OFL; the release build's, in Medabots-Translation/assets/fonts): titles
`--ui-title-font "NotoSans[wdth,wght].ttf@800,70"`, skill labels `--ui-label-font Silkscreen-Regular.ttf`; without them both use `--ui-font`.
The label font also draws the art's gradient words (CONSUMPTION, NEXT Lv., EQUIP, MEDAPART NAME, ( E ) SEX, ARMOR,
the Medapart stat names) and the game's digit sets (medal level, Medaforce gauge, tall digits): letters 1 GBA pixel
closer than the font's (`track` -1), word space 3 px, fill rows and rim from the art's palette. The numbers come from
`port_ui_number` (src/engine/common.c `PORT_NUMBER`), drawn right-aligned while the cells still show them. "Lv." beside a
level and the status screen's "/" stay as art: Silkscreen has no small "v" (the word would take 16 px of 10) and its
slash is a blot at that size.
The Medaparts list's type name (HEAD, RIGHT ARM, LEFT ARM, LEGS: 20 tiles each, swapped with L / R) is a word in the
titles' face: found by its first tile in BG0's map and centred between the L and R icons. A sprite-font glyph under an
opaque pixel of a BG drawn in front of it (OAM priority) is not drawn, as on the GBA.

`@weight,width` are the axes of a variable font (Noto Sans: weight 100-900, width 62.5-100; Roboto: width 75-100;
@300,75 = Condensed Light). The labels' Noto Sans is at 96% width: at 100% pt-BR's MEDALHA RUBBEROBO does not fit.
The dialogue's faces the options screen offers (SCREEN tab, Dialogue font / Dialogue size; `text_font = <name>`,
`text_size = 0|1` in options.ini; `--text-font NAME` / `--text-size 1` on the exe for tests): `--ui-msg-faces
"NAME=TTF[@axes][!px=em,cap];..."`, the first the default. Each face bakes its normal, alternate and by-character
fonts (ui_text.py `msg_face_fonts`); the one equal to `--ui-msg-font` reuses fonts 1 / 2. `!px=em,cap` marks a pixel
font (em and capitals' height in font units): drawn without smoothing, whole font pixels of 3/4 GBA px (NORMAL) or
1 px (LARGE). LARGE: capitals 6.4 px instead of `--ui-msg-cap` (the message window only; the sprite text and the
options' notes keep their size, in the chosen face). The faces of 09/12/2026 (all OFL, in the user's Fonts folder):
NOTO SANS `@500,100` (default since 16/12/2026: the same family as the kana's Noto Sans JP), ROBOTO `@500,100`,
ROBOTO CONDENSED `@300,75` (the old one), ROBOTO THIN `@100,100`, ATKINSON
(AtkinsonHyperlegibleNext-Regular.ttf), OPENMONO (OpenMono-Regular.ttf), FUSION PIXEL
(fusion-pixel-10px-proportional-latin.ttf `!px=10,7`).
`--ui-cap` / `--ui-msg-cap` (capital height in GBA pixels of the labels / of the message, sprite-font and Yes / No
text, default 5 / 5.4; 0 = the game's fonts), env MEDABOTS_UI_FONT / MEDABOTS_UI_MSG_FONT. The labels' strings
(names in `tools/native/ui_text.py` SCREENS, English by default): `--ui-text FILE` (`name = text`), or `--lang
pt-BR`, which takes `Medabots-Translation/translation/<lang>/ui_text.txt` (next to this tree or one of its parents, or
env MEDABOTS_TRANSLATION). A string that does not fit stops the build with its width. With `--lang`, the
screens' art the translation edited (`ui_referencia/telas/<screen>/bg<n>.png`, compared with the untouched extraction
in `ui_referencia/_original/telas`) goes into the game too, tile by tile: a longer word gets free VRAM tiles and new
tilemap entries (`free_tiles`, `apply_art`); edits over text drawn at the window's resolution or over what the game
draws itself (gauges, digits: `game_draws`) are left out, and the build prints a `ui art:` line for each change.
`tools/native/dump_layers.py DUMP [SHOT.bmp] OUT` turns an exe `--dump` (any screen the port reaches, e.g. a battle
with `--battle ID@FRAME` after the save is loaded) into the same per-BG layers plus `obj.png` (the sprites). The exe's `--original-ui`
keeps the game's text; `--shot-hd file.bmp` saves the last frame at the window's size (with `--shot-every N PREFIX`
also PREFIX_<frame>_hd.bmp). Every screen with drawn words has its HD text now, the link menu, the trades, the name
change shop, the race, the town map and the test mode last; their pictures stay tiles (the Medal's "Lv.", the town
map). A screen whose own tiles the game later fills (digits, the Medal's icon) marks that room `busy`, and a screen
whose art only changes cells the game itself writes over gets a `sentinel` cell (how the port tells the screen is
still up). A translation's graphics sheet laid out for other frames than the game's (the J's CommonObjTilesLz, the
Spain ROM's MedalSceneBgTiles) is kept out with a `graphics <lang>: laid out for other frames` line.

### Credits (third-party assets of the PC build)

- Switch Button Icons [Essential pack] © 2023 by Gioele Casazza, CC BY 4.0
  (https://gioele-casazza.itch.io/switch-button-icons-essential-pack). Not in the repository: pass its folder to
  `--ui-icons`. A release built with them must carry this credit. Nintendo Switch is a trademark of Nintendo; the
  set's author is not affiliated with Nintendo.
- Input Prompts 1.5 by Kenney (www.kenney.nl), CC0 (https://kenney.nl/assets/input-prompts): the Xbox,
  PlayStation and keyboard button icons. Not in the repository: pass its folder to `--ui-icons-kenney`. The game
  then picks the set at run time: `--buttons auto` (the default: the last device used, a controller by its SDL type)
  or `switch`, `xbox`, `ps`, `keys`, `gba` (the game's own icons and arrows). Xbox and PlayStation are trademarks
  of their owners.
- Roboto (Google), SIL OFL 1.1 / Apache 2.0, when built with `--ui-font` Roboto.
- The other faces of the release build, all SIL OFL 1.1: Noto Sans, Noto Sans JP, Silkscreen, Atkinson Hyperlegible
  Next, OpenMono (also the fallback for the heart), Fusion Pixel. Their copyright lines are in
  `tools/native/release/THIRD_PARTY.txt`, the licence texts in `tools/native/licenses/`.

## Mods

New Medabots go in `mods/<mod>/` next to the exe as JSON files (a base bot of the game, names in the three
languages, stats, palette, shops, random encounters); they take the reserved bot slots 328-1999 of the mod-slot
build, and the options have a MODS tab to turn them on and off. A mod can add a ruleset (manifest.json `rulesets`: a base of 2core / shingata / navi plus Expanded groups by bot key, gPortPlanAll from tools/native/rulesets.py; listed after the six, saved as `mod:<id>:<key>`; port_rulesets.c builds its plan; mods_example/example_ruleset). Everything a mod author needs is in
[docs/MODS.md](docs/MODS.md) ([pt-BR](docs/MODS.pt-BR.md)); `--mod-check DIR` checks one mod and exits.

## Packs (Shingata Medarot, Medarot Navi)

Another game's content never ships (docs/superpowers/specs/2026-12-10-pacotes-rom-design.md): the player imports
their own ROM of it, once. Bot ids are fixed by the tree's `bot_ids.json` (Shingata 120-179, the user's Metal Beetle
and Head Scissors 180-181, Navi 182-327), whatever packs are there.

- **Build** (`tools/native/build.py` `write_packs`): `tools/native/pack_recipe.py` finds every piece of the image
  that came from the Shingata / Navi ROMs (the Navi's `sNaviImg*` pictures through the ELF's symbols; the Shingata's
  `gExpBin` blocks and raw runs, its part records) and writes `build_native/packs/<pack>.<version>.rcp`, a recipe per
  ROM version (Kabuto, Kuwagata): `COPY` (raw bytes), `FLIP` (an LZ77 picture mirrored, as `decomp_navi.py`
  `flip_picture`), `RECOLOR` (a Malias mini through a 16-colour table, as `mini_palette.py`). Each is replayed in
  Python on both versions and must give the image's bytes, and both versions must take out the same pieces. A piece
  of the packs' regions no recipe explains stops the build unless `tools/native/pack_keep.txt` lists it (its sha1 and
  why, after review: today the user's own art, Windclap, Metal Beetle and Head Scissors, and two table words that read
  as an LZ77 header); `--write-keep` adds the new ones for review. `build_native/base.gba` is the image with the
  explained pieces zeroed: `patches/medabots.bps` is made from it. Slow (~10 min): only when the image changed (`packs/image.crc`).
  Without the packs' ROMs on the build machine the patch keeps their content (not for a release: the audit refuses).
  `build_native/pack_ids.c`: each pack's ids, from `bot_ids.json`.
- **Exe** (`platform/pc/port_packs.c`): `port_pack_import` takes a ROM (the recipe whose CRC32 matches), replays it
  and writes `packs/<pack>.bin` in the data folder, stamped with the base image's CRC (another build: import again).
  The cache is read with every bound checked without 32-bit wrap (a corrupted file is ignored, not a crash); a cache
  made for another build counts as not imported (the first-run screen asks for the ROM again). Opening another save
  (a new game included) forgets the last one's kept-aside and stood-in pack parts (`packs_forget`). A locked slot
  (below) is never a NEW GAME+ source. The file pickers are the wide (Unicode) ones: any folder name works.
  At boot (`port_packs_boot`, after `port_load_rom`) the imported packs are written into the image; a pack is
  present when its places hold something (also a dev image, which has them). A pack's absent bots:
  `port_bot_present` 0 (pages, lists, give-all skip them), extra encounters with one of them are not drawn
  (`port_setup_present`, prebattle.c), their parts in the inventory are kept aside, and a part the team wears makes
  the bot stand in as a game bot (same mini sprite, else the same leg type; port_mods_apply.c). The SHINGATA / NAVI
  rulesets need their pack (`port_ruleset_pack`): unavailable at NEW GAME, and a slot of theirs is dim in CONTINUE,
  does not open and is skipped by the title's latest save, with the note `pcp_needs_<pack>`.
- **Player**: the first-run screen (after the ROM: SHINGATA / NAVI, CHOOSE ROM or the file dropped) and the options'
  MODS tab (a row per pack, changed only from the title screen: NOT ADDED, A picks the ROM; added, A / left / right turn it ON / OFF, `packs\\<id>.off` in the data folder skips its file at boot; both from the next start). `--first-run-script` takes
  `pack FILE`; `--image-dump FILE` writes the image at the end (tests/test_packs.py: base + packs = the full image).

## Package

A release holds `medabots.exe`, `SDL2.dll`, `funcs.txt`, `native.txt`, `patches/` and `mods_example/` (a sample
mod, not active: copy it into `mods/` to try it). It never holds
`medabots_rokusho.gba`, `game.bin`, `portable.txt` or a `.sav`.

What may go in (the rule of 11/12/2026, docs/superpowers/specs/2026-12-10-pacotes-rom-design.md): the game's own
versions (Rokusho / Metabee USA and Europe, Metabee Spain, Medarot 2 Core Japan) may be in the exe and the patches
(the version converters, the KABUTO scripts, the J battles and characters, the Spanish); **another game** (Shingata
Medarot, Medarot Navi) never: its content becomes a pack the player imports from their own ROM.

- **`tools/native/package.py`** `--tree T --version V --out DIR --rom OTHER... --same OWN...` makes
  `Medabots-Native-V/` (the files above, `README.txt`, `LEIAME.txt`, `THIRD_PARTY.txt` from `tools/native/release/`,
  `LICENSE.txt`, `licenses/`, `docs/MODS*.md`), runs **`tools/native/release_audit.py`** on it and only then writes
  the zip and `SHA256SUMS.txt`. `--rom`: the other games' ROMs (Shingata and Navi, Kabuto and Kuwagata); `--same`:
  the game's versions.
- **The audit** refuses ROM images, saves, `game.bin`, `portable.txt`, `options.ini`, and any aligned 32-byte block
  of a file (of a BPS: its literal TargetRead bytes) that is in one of the `--rom` ROMs and in none of the `--same`
  ones (the engine the games share). Zero fills and plain counts (bytes or 16-bit words) are no proof; a block that
  is not game content goes in `tools/native/release_allow.txt` with why (the name grid's letter codes, pt-BR lines
  that read the same as another language, the C library's powers of ten).
- Until the packs land, `patches/medabots.bps` carries ~357 KB of the Navi and ~152 KB of the Shingata: the audit
  refuses the package for that patch (`test_package.py` reports it as pending). Data the game needs from the image is
  read from it at run time (the options' tab colours: `port_opt_tab_palette`), never baked.

- **Version** (`port_main.c` `PORT_VERSION`): kept in the exe as `MEDA2RECORE_VERSION=x.y`; `--version` prints it.
  Meda2Studio has the same number (`<Version>` in its csproj), reads the exe's without starting it and refuses Play
  when they differ: both ship in the same release (the Studio's zip unzips to `meda2recore-<v>/studio`). Raise both
  together.

First run (`platform/pc/port_first_run.c`): with no cache and no image next to the exe, the game's window opens on a
screen in the build's own fonts (no game graphics: the game is not there yet), in the language of options.ini:
the language (left / right), CHOOSE ROM (the file picker) or the `.gba` dropped on the window, QUIT; then the ROM
that was taken (`pfr_rom_<patch>`) and IMPORT SAVE (a `.sav` of 8 or 64 KB copied to the first free
`saves/slotNN.sav`, opened and converted as any slot) or PLAY. Keyboard, controller (the pad it opens is the one the
game then reads) and mouse. Its texts are `pfr_*` (OPT_TEXT and the three ui_text.txt). `--first-run-script FILE`
(tests: one action a frame, `lang CODE`, `drop FILE`, `save FILE`, `shot FILE`, `play`, `quit`). `--rom FILE` still
imports with no screen.

The setup page (`web/setup`, English and Portuguese) does the first run in the browser: the player's ROM through the
package's own patches (`bps.js`), the language and a save go in a folder `setup/` inside a copy of the release package
(`archive.js`: a zip gets entries added, a tar.gz is written again), and nothing is uploaded. The game reads
`setup/game.bin` in place after its cache (`port_import.c`) and takes `language.txt` and `save.sav` once
(`port_setup_folder`: they become `.done`; a save that finds every slot taken waits). **`tools/native/build_site.py`**
`--packages DIR --version V --out DIR` makes the site from `package.py`'s folder and refuses a game that does not know
`setup/`. Tests: `test_setup_folder.py`, `test_setup_page.py`.

## Run

`build_native/medabots.exe` (dev: it loads `medabots_rokusho.gba` next to it) — keys: arrows, Z = A, X = B, Enter = START, Backspace = SELECT, A = L, S = R,
Tab = fast. Gamepads work through SDL. Fast forward: keys 1-5 of the main row (not the keypad), or R2 / L2 (ZR / ZL)
one step up / down; `--speed N`. F11 or Alt+Enter: full screen.

Options screen (PC only, `src/menu/options_screen.c`, mode 2 state 13): the title menu's Options and the field
menu's 5th entry, OPTIONS, open it. The title menu has no options panel on the PC (title_menu.c clears it): only
CONTINUE / NEW GAME / OPTIONS, so a translation draws those three words and nothing more. Tabs with L / R: GAME (text speed, messages, Robattle time, battle music,
battle animations, game speed), SCREEN (HD / GBA text, dialogue font and size, full screen, picture FIT / INTEGER), SOUND (volume),
CONTROLS (button icons, the keyboard's keys: A on a row, then the new key; Escape cancels; a key another button
had is swapped). The game's own options stay in the save as before; the PC's go to `options.ini` in the data folder
(`platform/pc/port_options.c`), saved on leaving the screen; `--hidden` runs ignore it. The screen is the Medaparts
list's art rebuilt at run time (title bar, bars, message box, cursor); its words come from `OPT_TEXT` in
`tools/native/ui_text.py` (keys `pco_*` in `ui_text.txt`), drawn by `port_opt_*` in `port_text.c`.
The descriptions (`pco_*_d`) may hold marks: `{A}` `{B}` `{L}` `{R}` `{START}` `{SELECT}` `{ZR}` `{ZL}` draw that
button's icon in the current set (its name in GBA mode), `{K:F11}` a key cap. With the game's text (Text: GBA / `--original-ui`) a tab shows the translation's
edited BG1 if there is one, and no HD words over it (`ui_referencia/telas/OptionsScreen/bg1_<ptbr|es|en-US>_<tab word>.png`, in any language's folder;
title, tab word and L / R drawn in it; its own colours go to BG palette rows 11-13; `bg1_<lang>_green.png` gives the
title's part for the options opened from the title screen). With the game's text the descriptions (the options', the RULES
screen's) are written in the game's own font, `FONT_GBA` in port_text.c: gFontGlyphs / gFontWidths of the image (the
player's ROM), every character the dialogue has, accents included, each glyph's shades 2-15 drawn as the ink at that
coverage on the GBA's pixel grid; it is wider than the HD faces, so a description must fit two lines of 206 px in it
(the texts were measured so). The rows' words and values (options, save slots, RULES) too, at the font's own size, on the GBA's grid (a value is not narrowed then). The save slots' words beside the list too: the picture's lines become three (Rules, Time, the date without its label, `port_slot_describe`) and a note sits under them (`NOTE_Y`), four lines at most before the screen's bottom (the notes were shortened so). The font has no ';' nor '+': drawn from its own ':' over ',' and '-' with a stroke across (in the dash's darkest shade). Text: GBA / HD changes the options screen at once (its title art reloaded, as the language), the other screens on entry. With the game's text the dialogue's font and size rows are grey and do not change (they only set the HD dialogue). The value arrows are then the game's pixel arrow (kArrowTile) too. And `{A}` in a description or note is the game's A icon (the shop's "A ··· DECIDE": tiles 34, 35, 47, 48 of gShopMenuBgTiles2, gShopListBgPalettes row 2, read from the image). With the game's text, the field menu's labels come from the translation's
`telas/FieldMenu/<medawatch|item|vehicle|save|options>.png` (96x16 each, the whole 12 x 2 label; white touching the
edge is empty) in the labels' palette; without options.png, OPTIONS is `OptionsScreen/menu_opcoes_<lang>.png`. 
Widescreen (SCREEN tab, Widescreen; `widescreen = 0|1` in options.ini, `--wide` on the exe): the frame is 360 x 160
(port.h PORT_WIDE_W / PORT_WIDE_PAD), the GBA's 240 in its middle. Only the field while walking the map
(`port_wide_field`: game mode 1, state 1), its START menu over it (mode 0, state 1) and the Vehicle window (mode 1,
state 2) are drawn over all 360, the menu at the wide screen's right edge (`gPortWideUi`: BG layers narrower than 512,
sprite entries below the field's 47, the Vehicle cursor's 0x7F and the HD text 60 px right; a menu's sprite is drawn
only inside the menu's 240, as the Vehicle icons stay parked past it after the window closes); every other screen
keeps its 240 with black sides,
the window keeping one size. The game itself runs as on the GBA (the camera, the on-screen tests, the free actor
slot): port_ppu.c draws columns -60..299, the field's 512-wide BG layers inside their map only (`gPortWideBgW`,
backdrop outside it, never wrapped), every other layer empty on the sides; oam.c keeps each sprite's whole X
(`gPortObjX`, the OAM's 9 bits wrap) and culls past the wide edges; map_objects.c `field_wide_entities` shows the
NPCs and script actors that are only outside the 240 for the OAM build alone and puts them back after it. Checked:
the middle 240 of a wide run equals the plain run frame by frame. The camera is the game's; near a map's edge the wide
frame slides into the map so the map reaches the screen's edges (`port_wide_shift`, `gPortWideShift`: the 512-wide
layers, the field's sprites from entry 47 on and `field_wide_entities` move with it, the dialogue and menus stay), and
a map narrower than 360 is centred. Past the map's edge only the backdrop shows, no sprite of the field either.
Scenes in widescreen: tools/native/wide_scenes.py (its docstring) makes `build_native/wide_scenes.c` from what was
measured in tools/native/wide_scenes.json: script actors that appear or vanish in sight on the sides are born 4 tiles
further out and walk 4 steps more (60 px past a sprite at -16 / 240 is 3.75 tiles; the json's `far` scenes, still
in sight with the frame slid at a map's edge, 8, or as many as a Move holds, 15 steps), bytes only, checked against the
image and applied at boot in both modes (platform/pc/port_wide_scenes.c; `--orig-scenes` leaves them as on the GBA),
so a scene lasts the same in either. `manual` in the json holds hand edits (script 19's pair walking in together).
Left as they are: rooms narrower than 360 whose actor is born at their own edge (scripts 583, 586, 587, 590, 1901,
1909-1911), 22 (an actor that stands while the player walks up to it), map NPCs a script adds near the camera
(`npcs_only`) and the scripts the tour could not run (`unmeasured`). The tools: `--wide-log FILE` writes each NPC / actor appearing out of nothing or vanishing on the wide
sides (`frame script= area= slot= appears|vanishes x=`, x on the GBA's screen). `--goto AREA,X,Y@FRAME` and
`--run-script ID@FRAME` put the player somewhere as a door does and start a map script there (`--event-counter ID=N`:
that event's counter set to N as it starts, to play a scene the save has passed; `--name-entry MODE@FRAME`: the
name entry opens there, MODE as `gNameEntryMode`, any `switch_game_mode` mode; `--screen MODE,STATE@FRAME`: the
game state from the field, e.g. 2,20 the link menu, 2,16 / 2,17 the trades, 2,7 the test mode, 2,23 the town map,
3,4 the race, with `--substate N@FRAME` for a step, 2 to pass the link menu's wait for a partner); `--wide-tour
FILE[@START]` does both for each line "area x y script" in turn, A through the messages, its Robattles skipped as
won (the scene goes on as after a win).
Languages: with `--lang`, build.py generates every translation next to it (`build_native/ui_text_<lang>.c`, its names
with `_<lang>`; `--langs` limits them) and `ui_text.c` chooses: `gPortUi` points at the one shown (port_text.h maps
`gPortFonts` etc. through it). The options screen's Language row (GAME tab) changes it at once there, the other
screens from the next one on; `language = <code>` in options.ini. The game's own text follows it too (tools/native/game_text.py: the translation's `text/` folder, dialogue banks and the text tables, becomes `build_native/game_text_<lang>.c`; platform/pc/port_game_text.c copies it above the image and points the banks' and
tables' slots at it, the image's values back for a language without `text/`). Names the game already copied (the
field's name on the pre-battle screen) change on the next screen. Dev only while `text/` is the official Spanish:
those files carry the game's text.
GBA mode (the game's graphics) per language: a screen's `telas/<Screen>/bg<n>_gba.png` is its GBA version (the HD
mode keeps `bg<n>.png`, which for a USA-based translation is the HD art, bars cleaned of their words);
`gba_art = telas` in a translation's ui_text.txt (es: the Spain ROM's art; pt-BR: the user's GBA versions) takes
the whole `telas/` instead, but for the screens in `gba_art_skip` (their telas are the HD art). Those
cells and tiles are written in the GBA mode only, the game's back for the HD mode (the switch applies at once).
Two small sets come from telas/ too, in both modes: `BattleCross/` (the part cross's letters: H R L, es C D I, pt-BR
C D E; lit and `_apagado`) and `ChoiceMenu/sim_nao.png` (Yes / No, grey levels = palette index x 17).
The graphics sheets (`ui_referencia/graficos/<gName>.png`, or `<gName>_gba.png`) replace the game's sheet of that
name when the language is shown, in both modes: the decompressors (src/engine/decompress.c, port_bios.c) hand out
the language's tiles (port_art_override), each colour back to the index the game's sheet (pt-BR's graficos, the
USA's) has; a sheet of another size than the game's is left out. `--lang <code>` picks the language for a test run.

Save slots (PC only, `src/menu/save_slots.c`, mode 2 state 14): CONTINUE and NEW GAME open a list of 10 saves in
`saves/` of the data folder (`platform/pc/port_save.c`): `slotNN.sav` (the same 8 KB EEPROM image as before, it
still opens in an emulator), `slotNN.bmp` (the field as it was when B opened the field menu before saving; its
picture in the list) and `slotNN.ini` (when it was saved, its ruleset), written when the game saves. Eight rows show
at once (the list scrolls), each with the player's name; a NEW GAME+ save has a star in its bar's right cell (the
Penguin's Full Body Repair star colours, a glint now and then). No message box beside the slots: under the picture,
two lines in the labels' pixel face (`port_opt_label`) give the ruleset, the play time (no 100-hour cap on the PC)
and when it was last played (`pcs_date`, strftime's format, per language); the hints (empty slot, replace this save?,
not finished) are wrapped under them or in the empty picture's place (`port_opt_note`). Only the rulesets' list
opens the message box (the text window, BG0 from row 13), for their descriptions. The title menu loads the newest slot behind it (CONTINUE only when one is valid: magic and checksum as
validate_save_data). NEW GAME on a used slot asks first; the old save is replaced only when the new game is saved, so
the game's own "a new game erases the save" prompt is skipped. The first run without slots makes the old
`medabots.sav` slot 1 (a copy). The GAME tab of the options screen shows the ruleset, greyed (chosen at New Game,
kept with the save). After the slot, New Game lists the rulesets (KABUTO, KUWAGATA, 2CORE, SHINGATA, NAVI,
Expanded; `pcr_*` texts): the ones the build has (`port_ruleset_available`) can be picked, the
others are greyed; B goes back to the slots. The ruleset picked goes to the slot's `.ini` when the game is saved.
What a ruleset changes (`platform/pc/port_rulesets.c`, tables from `tools/native/rulesets.py` -> `build_native/rulesets.c`):
the fixed encounters of the added bots in random battles (Expanded: the image's own, `data/encounters_new.json`;
NAVI `encounters_core_navi.json`; SHINGATA `encounters_core_shingata.json`; 2CORE only the 9 core bots of
`encounters_new.json`), made at run time from the image's encounter groups (no game data in the program), and the
Medachange (`bot_can_medachange`: NAVI and Expanded only); in KABUTO the Medabots Weekly lecture is the Metabee EU ROM's
(`port_version_bot`: the parts that drop in, frames 0x504-0x507 / 0x50D of the show's art coloured by
`gWeeklyObjPalettes[0x40]`, Medabot 0x2B, pose 0x2C and its sounds; `src/cutscene/medabots_weekly.c`). A ruleset is offered when the image has its bots.
NEW GAME+ (design: `docs/superpowers/specs/2026-12-08-new-game-plus-design.md`): the ruleset list's last row
(`pcr_ngplus`), offered when another slot holds a finished game (story phase >= `gPortNGPlusPostgamePhase`, the
post-game) and the image has the NG+ tables (`--version-rulesets` runs `../Medabots/tools/ngplus_build.py`, which
appends them and writes `ngplus.json`). It then lists the finished saves (`pcs_title_ngplus`; the others greyed,
`pcs_ngplus_need`); the one picked is only read, never written. The new game keeps that save's ruleset, gets its
Medals at level 1 with their skills (none set in a Medabot) and its Medaparts, the parts of its team added back to
the inventory (`save_slots_ngplus_apply`, from `new_game_init`); the Tinpets come in the story's order as in a new
game. The slot's `.ini` gets `ngplus = 1` (its star in the list) and `port_ngplus()` makes the
battles use the NG+ tables, picked by the story phase (`gNGPlusPhaseTier`: the Tinpets the player has by then): up to 3
bots, the floors 30 / 50 / 70 / 120 (post-game),
bosses and rivals 10 above max(original, floor), Koishimaru's copy past level 100.
KABUTO / KUWAGATA: playable (`../Medabots/tools/events_rulesets.py`); the intro still shows both versions' Medabots.
Name entry (`src/menu/name_entry.c`): the Spain ROM's grid in every language, two pages (capitals; small letters)
with the accents, switched by the abc / ABC box at the end of the digits' row or Select. `tools/native/name_grid.py`
makes `build_native/name_grid.c` from `translation/es/ui_referencia/telas/NameEntry` (no such folder: the USA grid);
the title, the hint and the buttons are the language's (`ne_*` in ui_text.txt). The sprite font stops at code 0x4E:
an accented letter shows its plain one there (`port_code_base`), the HD text the real one.
With the HD text the grid's letters (and the box's abc / ABC) are drawn in the dialogue's face the options chose,
as the name typed above it: `name_grid_draw` blanks the grid's BG1 cells and reports each letter to
`port_name_grid_cell` (`draw_name_grid`: centred on its cell, on the art's baseline, the art's dark blue, narrowed
when wider than 7 px); `--original-ui` puts the art back. Code 0x4C is $ there, as the name shows it (the Spain
art has the euro). A character a face lacks (the heart, 0x4B: Roboto, Atkinson) is baked from
`FALLBACK_FONT` in `tools/native/ui_text.py` `bake_atlas`: `MEDABOTS_UI_FALLBACK_FONT`, else OpenMono (SIL OFL,
credited in a release), else Segoe UI Symbol (Windows' own: dev builds only).
Soft reset: the game's own, A+B+Select held and Start (`check_soft_reset`, back to the logos). It clears IWRAM, so
`gSoundWork` is 0 until sound_init: the PC's VBlank and FIFO refills skip the sound then (the GBA reads address 0).
`--rom file` takes this build's image or a ROM to import; `--save file` plays that one save, without slots (tests);
`--slots dir/` uses the slots of that folder.
Battles: `--battle ID@FRAME` starts Robattle ID at that frame, like the debug menu's "Battle" entry (needs a
save with a team, e.g. one from the original game). `--encounter FRAME` starts a random Robattle of the area instead (the
Rubberobo Medal prompt shows only there). `--shot-every N PREFIX` saves PREFIX_<frame>.bmp every N frames.
Test options: `--hidden --frames N --shot file.bmp --keys script.txt` (lines `frame hexmask`), `--trace`,
`--wav file.wav` (record the sound), `--mute`. Sound debugging: `MEDABOTS_AUDIO_SOLO=<hex mask>` (PSG 1-4 = 1, 2,
4, 8; FIFO A = 10, B = 20) plays only those channels; `MEDABOTS_AUDIO_TRACE=1` prints the sound registers every
30 frames.
If no frame finishes for 3 seconds, the watchdog prints where the game is stuck.
Medachange form's armour panel (PC, `src/battle/effect_sprites.c` under PORTABLE): one bar with the form's HP
(`medachangePool` of `medachangePoolMax`) and the whole-body icon in a bigger frame, from the translation's
`ui_referencia/telas/BattleAttack/bg1_medachange.png` (`tools/native/form_panel.py` -> `build_native/form_panel.c`;
no art: the four bars). The art's cells go on the part icons' tiles (0x340.., reloaded with every panel), each pixel
matched to the loaded palettes; BG1 moves 1 px left and 4 px down while the frame's corner cell is on screen
(`armor_panel_nudge`, from the VBlank), and the numbers sit one cell left of the art's (3 px off it: the GBA's
cells cannot move them the art's 5 px). The form ending while the panel shows puts the four bars back.

## Ideas (to think about, not started)

- Medals screen: keep it as in the game, and also reach it (and the other Medawatch pages) by paging with L / R.
- Tile-drawn hints on the other screens (Medabots, Medaparts, ...), after the Medals pilot (see above).
