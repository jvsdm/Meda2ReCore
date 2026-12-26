# Mods cookbook

A mod is a folder of plain text files (JSON, and Lua for story scenes) inside `mods/`, next to `meda2recore.exe`. You edit no ROM and need no
tools: a text editor is enough. The game reads the mods when it starts.

Every field is described in the [Mods reference](../MODS.md). This page is the short way in, one recipe at a time.

## Before you start

- Mods are listed in Options, tab **MODS**: one row per folder, ON or OFF. A change works from the next start.
- A mod with a mistake is grey on that tab, and the message box says what is wrong.
- To check a mod without starting the game, run this in a terminal in the game's folder:

  ```
  meda2recore.exe --mod-check mods/my_mod
  ```

  It prints `ok: ...` or the first mistake.

## Recipe 1: your own ruleset

The download already has one: `mods/example_ruleset`. Copy that folder and change the copy.

1. Copy `mods/example_ruleset` to `mods/yourname_rules`.
2. Open `mods/yourname_rules/manifest.json` and change:
   - `id` to `yourname_rules` (it must be unique; lower case letters, digits and `_`);
   - `name` to what the MODS tab shows;
   - inside `rulesets`: `key`, `name` and `description`.
3. Pick the `base`: `2core`, `shingata` or `navi`. Your ruleset starts from that one: its story, its Medals and
   its fixed Robattles.
4. Pick the extra Medabots in `bots`. They are keys of the Expanded's Medabots (`core/...`, `shingata/...`,
   `navi/...`, `binario/...`); each one adds every Robattle group it has in the Expanded.
5. Start the game. NEW GAME, pick a slot: your ruleset is on the list after the game's six.

```json
{
 "id": "yourname_rules",
 "name": "My Rules",
 "version": "1.0",
 "api": 1,
 "author": "you",
 "rulesets": [
  {
   "key": "beetles",
   "name": { "en-US": "BEETLES", "pt-BR": "BESOUROS", "es": "ESCARABAJOS" },
   "description": { "en-US": "2CORE plus one extra Medabot.|Made by me." },
   "base": "2core",
   "bots": ["binario/metalbeetle"]
  }
 ]
}
```

- `|` breaks the description's line. It has two lines.
- A language left out shows the English text.
- Once people have saves with your ruleset, do not change its `key` or the mod's `id`: the save finds the ruleset
  by them.

## Recipe 2: your first Medabot

`mods_example/sample_bot` adds STARFINCH, a Medabot built on Noctobat.

1. Copy `mods_example/sample_bot` to `mods/yourname_bots`.
2. In `manifest.json`, change `id` and `name`.
3. Rename `bots/starfinch.json` to your bot's key, for example `bots/glowbug.json`.
4. In that file:
   - `base`: the game's Medabot it borrows its drawings, skeleton and attacks from (English name or number);
   - `names`: the bot and its four parts, up to 14 characters each (`en-US` is required);
   - `parts`: only the stats you want to change.
5. Check it with `--mod-check`, then start the game.

A new bot appears nowhere until you say where. Recipes 3 and 4 do that. To meet it, start a NEW GAME with the
CUSTOM ruleset: mods play there (or in their own rulesets), never in the game's six.

## Recipe 3: sell it in a shop

Add the shop numbers (0 to 14):

```json
"shop": [3]
```

Shops 2, 7, 10 and 14 are already full, so a bot listed there is not shown.

## Recipe 4: meet it in random Robattles

```json
"encounters": [ { "area": 0, "from_phase": 1, "chance": 5, "level": 8 } ]
```

- `area`: the map (0 = Riverview). The numbers are in `include/constants/areas.h` of the repository.
- `from_phase`: from which point of the story (0 to 7; the table is in the reference).
- `chance`: the % of that area's random Robattles.
- `level`: the bot's level (0 keeps the group's).

Encounters from mods count where the mod plays (CUSTOM, or its own rulesets) and in NEW GAME+.

## Recipe 5: new colours

Give 16 colours. Colour 0 is transparent.

```json
"palette": ["#000000", "#101828", "#2A3A5C", "..."]
```

Without `palette` the bot keeps its base's colours. The GBA keeps 5 bits per channel, so close colours can come
out the same.

## Recipe 6: names in other languages

```json
"names": {
  "en-US": { "bot": "GLOWBUG", "head": "GLOW HORN", "right_arm": "SPARK", "left_arm": "SHIELD", "legs": "HOVER" },
  "pt-BR": { "bot": "VAGALUME" },
  "es":    { "bot": "LUCIÉRNAGA" }
}
```

Each field left out shows the English one. Accents are fine; a character the game's font does not have is
refused by `--mod-check`.

## Recipe 7: change a talk of the story, in more than one language

Start from `mods_example/new_language`: copy it into `mods/` and rename the folder and its `id`.

1. `manifest.json` says `"api": 2`.
2. `main.lua` replaces a scene by its id. The example takes scene 205, the first talk with Dr. Aki, keeps the
   game's lines (`s:say_game`) and commands (`s:cmd`) as they were, and adds two lines of its own (`s:say`).
3. The mod's lines go in `lang/<code>/messages.txt`, one folder per language: `key = text`, `|` for a new line,
   `||` for a new box.

```
lang/en-US/messages.txt   french = <FB 00 13 00>This mod has French too:||Un mod peut parler français.
lang/fr/messages.txt      french = <FB 00 13 00>Ce mod parle aussi anglais:||A mod can speak English too.
```

Bring only the languages you want. The game shows the one picked in OPTIONS; a mod without it shows its `en-US`
lines, or else its first folder. French is not on the Language menu yet, so the example also says its French line
inside the English talk.

The scene plays in a CUSTOM game. Check it with `meda2recore.exe --mod-check mods/your_mod`:
`ok: 0 bots, 0 rulesets, 1 scene, 4 lines`. All the
calls are in [MODS.md, Scenes in Lua](../MODS.md#scenes-in-lua).

## Recipe 8: start the game somewhere else

A ruleset of your own (Recipe 1) can begin its story its own way: in another room, with the name entry first,
with another player sprite and a scene of yours. Add `start` to the ruleset in `manifest.json`:

```json
"start": {
  "map": { "area": 2, "x": 7, "y": 5, "dir": "south" },
  "name_entry": true,
  "player_name": "Henry",
  "player_sprite": 1,
  "scene": 205
}
```

1. NEW GAME, pick your ruleset: the name entry opens with "Henry" offered.
2. After the name, the player stands in area 2, tile 7,5, facing south, with sheet 1's look.
3. Scene 205 runs: in a mod with `main.lua`, replace it (Recipe 7) to tell your own opening.

Add `"team": [{"bot": "metabee", "medal": "kabuto"}]` to start with a Medabot already built; `medals` and `parts`
fill the lists. A bot can be its number, its name or a plan key; one part is `<bot>/head`.

Inside a scene, `s:warp(area, x, y, dir)` moves the player and `s:name_entry()` opens the name entry. Check it with
`meda2recore.exe --mod-check mods/your_mod`: a line `ruleset <key> start: area 2 (7,5) south, ...` lists what it
read. All the fields are in [MODS.md, start](../MODS.md#start-how-a-new-game-begins).

## Recipe 9: rooms of your own

A ruleset of your own (Recipe 1) can bring its own areas: a room redrawn, a door that leads elsewhere, a sign
that says something else. They are in the format of the Medabots tools' `data/maps`, one folder an area, in
`maps/` beside `manifest.json`:

```
maps/
  area_002/          area.json, collision.txt, warps.json, exits.json, npcs.json, sprites.json, tileanim.json
  gfx/               the graphics area.json names (tiles_*.lz, tilemaps_*.lz, palette_*.pal)
  _exit_messages.json
```

1. Start from an area a tool exported, and change what you want: `collision.txt` (one character a tile), a warp's
   `to_area` / `to_x` / `to_y`, an exit's `value`.
2. To give a sign words of your own, put them in `_exit_messages.json` and use the id as the exit's `value`:

   ```json
   {"messages": [{"id": 300, "text": "Ikki's house.|Keep out!"}]}
   ```

3. `meda2recore.exe --mod-check mods/your_mod` builds the areas as the game will: `maps: 1 areas, 12 KB`. An error
   names the area, the file and the field.
4. NEW GAME with your ruleset: area 2 is yours. Every other ruleset keeps the game's rooms.

An area id is 0-191, the game's own: a mod changes areas, it does not add new ones yet. All the fields are in
[MODS.md, Maps](../MODS.md#maps).

## Sharing a mod

Zip the mod's folder. Whoever gets it unzips it into their `mods/` folder.

- Make the `id` yours (`yourname_botpack`, not `my_mod`). Two mods with the same `id` cannot be on together.
- Do not rename a bot's file once people have its parts: the save finds the bot by the mod's `id` and the file
  name.
- A mod may not hold anything taken from a ROM.
