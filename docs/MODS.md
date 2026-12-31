# Mods: new Medabots as plain files

The PC build reads new Medabots from a `mods/` folder next to `meda2recore.exe`. A mod is a folder of JSON files: no
ROM editing, no tools. A mod bot borrows the skeleton and moves of a bot of the game (its `base`) and has its own
names, stats, palette, pictures (piece by piece, or the base's), shops and random encounters.

(Português: [MODS.pt-BR.md](MODS.pt-BR.md).)

## Try the samples

The game comes with `mods/example_ruleset` on: the EXAMPLE ruleset at NEW GAME (2CORE plus two extra
Medabots). Turn it off on the MODS tab, or delete its folder.

Copy `mods_example/sample_bot` into `mods/` and start a NEW GAME with the CUSTOM ruleset. STARFINCH is sold in shop
3 and turns up now and then in random battles in Riverview once the story reaches phase 1. Options, tab MODS lists it.

Copy `mods_example/new_language` into `mods/` and start a NEW GAME with CUSTOM: the first talk with Dr. Aki ends
with a few lines of the mod, one of them in French. See [Scenes in Lua](#scenes-in-lua).

Mods never change the game's six rulesets: see [Where a mod plays](#where-a-mod-plays).

## The folder

```
mods/
  my_mod/
    manifest.json
    bots/
      starfinch.json
      another_bot.json
```

`manifest.json`:

```json
{ "id": "my_mod", "name": "My Mod", "version": "1.0", "api": 1, "author": "you" }
```

| field | required | meaning |
|---|---|---|
| `id` | yes | the mod's id (lower case letters, digits, `_`; at most 31): make it yours, `yourname_botpack`, not `my_mod`; the save keeps bots by id, and two mods with the same id: the second stays off |
| `name` | yes | shown on the MODS tab (18 characters shown) |
| `version` | yes | shown on the MODS tab (5 characters shown) |
| `api` | yes | `1`; `2` for a mod with `main.lua` ([Scenes in Lua](#scenes-in-lua)) |
| `author` | no | |

Each file in `bots/` is one bot. Its file name (letters, digits, `_`, `-`; at most 31) is the bot's key: the save keeps the bot
by mod id and key, so do not rename a file once players have its parts.

## A bot

```json
{
  "base": "Noctobat",
  "names": {
    "en-US": { "bot": "STARFINCH", "head": "FINCH BEAK", "right_arm": "WING CUTTER",
               "left_arm": "WING GUARD", "legs": "TALON STEP" },
    "pt-BR": { "bot": "ESTRELINHA", "head": "BICO VELOZ" },
    "es":    { "bot": "PINZÓN" }
  },
  "parts": {
    "head": { "stats": { "armor": 30, "success": 40, "power": 12 } },
    "legs": { "stats": { "armor": 40, "evasion": 35 } }
  },
  "palette": ["#000000", "#101828", "...16 colours in all..."],
  "shop": [3],
  "encounters": [ { "area": 0, "from_phase": 1, "chance": 5, "level": 8 } ]
}
```

### `base` (required)

A bot of the game, by its English name (`"Noctobat"`, case ignored) or its number. The mod bot uses its drawings,
skeleton, animations and attacks, and starts from its stats.

### `names` (required: `en-US`, all five)

`bot`, `head`, `right_arm`, `left_arm`, `legs`; at most 14 characters each (the game's longest name). Any other
language goes next to it by its code (`pt-BR`, `es`, `ja`, `fr`, `zh-Hant`...), as many as you want, and is optional
field by field: what is missing shows the `en-US` one. In the languages the game has (`en-US`, `pt-BR`, `es`, `ja`)
only characters of its font are accepted: accented Latin letters, hiragana and katakana are fine, and `--mod-check`
names the one that is not. Japanese letters take more room, so a name all in kana has at most 12. The names of a
language the game does not have yet are kept in the file and not checked against the font. Medal names (at most 7
kana) and a ruleset's `name` and `description` take the same codes.

### `parts.<part>.stats` (optional)

`<part>` is `head`, `right_arm`, `left_arm` or `legs`. Each field written replaces the base's; the rest stays.

Head and arms:

| field | range | meaning |
|---|---|---|
| `medal_compat` | 0-29 | Medal compatibility (one of the game's 30 Medals) |
| `technique` | 0-70 | the skill: the game's list (0-59) or a Medarot 3 action (60-70, below) |
| `speciality` | 0-7 | the part's speciality (the game's 8) |
| `female` | 0-1 | female part |
| `armor` | 1-255 | |
| `success` | 0-255 | |
| `power` | 0-255 | |
| `chain_reaction` | 0-1 | the ◎ mark |
| `uses_or_charge` | 0-255 | head: uses; arms: charge |
| `radiation` | 0-255 | |
| `buy_price` | 0-255 | the shop price is this × 100 |
| `u10`, `u12`-`u15` | 0-255 | bytes whose use is not known: keep the base's |

Medarot 3 actions, techniques 60-70 (Meda2 ReCore only; none of the game's parts has them):

| technique | name | what it does |
|---|---|---|
| 60 | Reflect | A stance, like the CntrAttk's: any hit on the bot is sent back. Works with a chance of 50% + success (at most 95%). |
| 61 | DmgReduce | A stance: each hit loses the part's power (at least 1 is left). Same chance. |
| 62 | PerfDisabl | A stance: the next hit is nullified, then the stance ends. Same chance. |
| 63 | Countdown | Attack; on a hit the target gets a countdown and shuts down at its next action once time is up. The more power, the shorter the time (400 / power). No trap, guard or stance stops it. |
| 64 | Homesick | Attack, as the Countdown; while charging, the target may turn back without acting (power / 4 % each moment). |
| 65 | ScanClear | The target's team loses its Scout bonus. It can Scout again. |
| 66 | ConcealClr | The target's team loses its Conceal. It can Conceal again. |
| 67 | Buff Clear | The target loses its positive effects (AutoRecover, Boost, Conceal, Power Up, Iron Wall, guards against statuses) and gets none while the status lasts (success = its time). |
| 68 | StanceBrk | The target guarding or in a stance loses the part it does it with (the head: it is defeated). Else it fails. |
| 69 | SpdChange | As the Change: the part turns into a random part with Sword, Hammer, Rifle, Chain Gun, Missile, Scout, Shot Trap or Boost Chrg. |
| 70 | AilChange | The same, into a part with Bug, Virus, Thunder, Freeze, Wave, Hold, Fire, Melt, Countdown or Homesick. |

Legs:

| field | range | meaning |
|---|---|---|
| `medal_compat` | 0-29 | |
| `leg_type` | 100-106 | the leg type |
| `speciality` | 0 | |
| `female` | 0-1 | |
| `armor` | 1-255 | |
| `propulsion`, `evasion`, `defense`, `proximity`, `remoteness` | 0-255 | |
| `buy_price` | 0-255 | price × 100 |
| `u10`, `u12`-`u15` | 0-255 | keep the base's |

### `parts.<part>.anim` (optional)

The move the head or an arm plays when it acts: a number 0-131 (one of the game's moves, as
`../Medabots/data/anim/seq/NNN.json` numbers them: 0 Sword, 1 Hammer, 2 Rifle...) or the name of one of the mod's
own [moves](#moves) (`"anim": "shoryuken"` plays `anim/seq/shoryuken.json`). Without it the part plays its skill's
move. The legs play none.

### `palette` (optional)

16 colours `"#RRGGBB"`; colour 0 is transparent. Without it the bot keeps its base's colours. The same 16 colours
go on all four parts, in every screen (battle, lists, shop). The GBA keeps 5 bits per channel: close colours may
come out the same.

### Art: `bots/<key>/art/` (optional)

The bot's own pictures, piece by piece; a piece with no file keeps the base's. A part is drawn in pieces (Metabee's
head is two, its legs five): `<part>_<n>.png`, `<part>` is `head`, `right_arm`, `left_arm` or `legs`, and `<n>` the
piece, 0, 1, 2... in the order of the base's part.

```
bots/starfinch.json
bots/starfinch/art/head_0.png
bots/starfinch/art/right_arm_1.png
```

- **Size:** the piece's (16x16, 32x32, 64x32...). A PNG of another size is refused with the size it must be.
- **Colours:** every pixel is transparent (alpha under 128) or one of the bot's 16 colours: its `palette`, or without
  one the base's head colours. Compared at 5 bits per channel. A pixel of another colour is refused with its place.
- **Pivot and joints** are the base's: draw the piece where the base's is, or move its turning point with
  [`pivots`](#pivots-optional); for a skeleton of its own see [`rig`](#rig-optional). On the right side the game mirrors the bot
  and draws each arm with the other arm's picture; the pieces for which the base has a picture of that side alone
  (the forearms of Metabee and Rokusho) keep their own, so each arm still holds its weapon.
- **The Medachange form** (a bot with `medachange`): `form_<part>_<n>.png` are the pieces of the form it borrows,
  in the form's own colours (each part's first piece's palette). They show whenever the bot is drawn transformed.

### `pivots` (optional)

```json
"pivots": { "left_arm_1": [2, -6], "legs_2": [-1, 3] }
```

A bot whose own art has other proportions comes apart when it moves: its forearm turns around the place of the base's
elbow. Here a piece (named as its picture, `<part>_<n>`) gets its turning point moved: `[right, down]` in pixels from
the base's pivot, -32 to 32, as the bot is drawn on the left side. The standing Medabot stays the same; only its moves
change. The Medachange form keeps the form's own.

### `rig` (optional)

A bot with a skeleton of its own: its pictures have any size (up to 128x128) and any colours, and the file says where
each one turns and where it hangs. The base still gives the moves, so choose one with the same pieces.

```json
"rig": {
  "head_1":      { "pivot": [10, 25], "joint": [-1, -10] },
  "right_arm_0": { "pivot": [5, 4], "joint": [-9, 0] },
  "right_arm_1": { "pivot": [6, 1], "joint": [-1, 7], "depth": -3, "side2": { "pivot": [7, 1] } }
}
```

| field | meaning |
|---|---|
| `pivot` | the pixel of the picture it turns around, `[right, down]` from its top left corner |
| `joint` | where that point sits: `[right, down]` from the pivot of the piece it hangs from (-128 to 128) |
| `depth` | -40 to 40, added to the depth of the piece it hangs from: lower is nearer the viewer |
| `side2` | `pivot`, `joint` and `depth` again for the right side of the field, as seen there |

What a piece leaves out is the base's. The pictures are in `bots/<key>/art/` as above, without the size and colour rules:
`<part>_<n>.png` is the bot on the left side, and `<part>_<n>_side2.png` (optional) the same piece on the right side, drawn
as it is seen there. Without it the game mirrors the first. Unlike a bot of the game, each arm keeps its own picture on
both sides. A piece with no picture is not drawn.

The game's poses push the shoulders and other pieces aside, for the wide shoulders of its own bots. A bot with a rig stays
together, as in Navi: the head and the arms only turn, each in its place on the piece it hangs from (a shoulder: on the
body, `head_0`), and the body turns on the hip's `pivot` (`legs_0`). Thighs and feet follow the poses, but never go further from
the picture they hang from than when standing. So put each `pivot` where the two pictures meet.

`palette` then only colours the small Medabot of the field and the lists. `pivots` is not for a bot with a rig, and a rig
needs its pictures. At most 255 bots have one.

### `medachange` (optional)

The bot transforms in battle as the Navi's bots do: with its four parts on, none broken and the Medaforce gauge full,
the MF cross offers Medachange. It borrows one of the game's 53 forms (its picture, and unless the mod says otherwise
its legs and its three Drives); `legs` and `drives` change them field by field.

```json
"medachange": {
  "form": 12,
  "legs": {"leg_type": 104, "propulsion": 40},
  "drives": {"a": {"technique": 2, "power": 40}, "c": {"emit": [0, 4]}}
}
```

| field | what it is |
|---|---|
| `form` | 1-53: the game's form (`--mod-check` prints `medachange: form N`) |
| `legs` | `leg_type` (100-106), `propulsion`, `evasion`, `defense`, `proximity`, `remoteness` (0-255) |
| `drives.a`, `.b`, `.c` | the Drives that take the place of head, right arm and left arm in the form: `technique` (0-70), `type`, `success`, `power`, `effect`, `anim` (255 = the technique's; or the name of one of the mod's [moves](#moves)), `emit` ([dx, dy], -128 to 127), `chain`, `class`, `amount` (0-255), `mf` (0-80: the Medaforce it costs, only where [the Drive pays](#medachange-paid-by-the-drive); left out: what the form's own Drive costs) |

The form's picture is in the Navi pack: with the pack off the bot has no Medachange (`--mod-check` says so). It
transforms in every ruleset the mod plays in, CUSTOM and the mod's own included.

Opponents use it too. With the gauge full, the AI takes the Medachange half the times it chooses its own command, and
always where its Medal's `rotation` says `charge`; it then stays in the form until the form's HP runs out. The game's
own Navi bots only do it once opponents may use their Medaforce (story phase 3); a mod's bot with a `medachange` does it
from the start. The AI keeps its normal form while none of the three Drives has a use (a bot alone whose form only
guards), so give a form that fights alone at least one Drive that attacks.

### `shop` (optional)

Shop numbers 0-14 (the game's shop stocks; a shop's stock changes as the story goes on). The bot's four parts are
sold after the shop's rows (the list scrolls past four). A mod's [shop file](#shops) for that shop that does not keep
the game's stock lists its own rows only: put the bot in it there.

### `encounters` (optional, up to 16)

| field | range | meaning |
|---|---|---|
| `area` | 0-65534 | the map, by number: `include/constants/areas.h` (0 = Riverview); 192 and up a mod's new areas |
| `from_phase` | 0-255 | from this story phase on (table below) |
| `chance` | 1-100 | % of the area's random battles |
| `level` | 0-99 | the bot's level; 0 keeps the group's |

The battle is the area's first random group with its first opponent replaced by the mod bot (the other opponents
stay). In a NEW GAME+ the level is raised to the game's floor for that point of the story. A bot's shops and
encounters count where its mod plays ([Where a mod plays](#where-a-mod-plays)), NEW GAME+ included.

Story phases:

| phase | from |
|---|---|
| 0 | new game: Riverview, Erika's first Robattle, the Screws |
| 1 | Nae's Medal: the warehouse, Koji, the Rubberobo disguise |
| 2 | the Town Map: Mt. Odoro, its marsh and cave |
| 3 | the Bat Medal letter: Medabot Island, the tournaments, the Witch's Castle |
| 4 | the night back home: Medaropolis, Rosewood, the Medalinks |
| 5 | Earthkrono: the dog statue, the sewer, the Rubberobo base, the colony |
| 6 | the tag game: the Kodine Kingdom in the past, Cafe Ole |
| 7 | the return to the present: the date, Erika kidnapped, Fiyun Fortress |

## A ruleset

A mod can also add a ruleset to the RULES list of NEW GAME (after the game's six). `mods/example_ruleset`
is one: 2CORE plus two extra Medabots. A mod with rulesets needs no `bots/` folder. In `manifest.json`:

```json
"rulesets": [
  {
    "key": "example",
    "name": { "en-US": "EXAMPLE", "pt-BR": "EXEMPLO", "es": "EJEMPLO" },
    "description": { "en-US": "2CORE plus two extra Medabots: a|ruleset made by a mod." },
    "base": "2core",
    "bots": ["binario/metalbeetle", "binario/headscissors"]
  }
]
```

| field | meaning |
|---|---|
| `key` | lower case letters, digits, `_`; at most 15. The save keeps the ruleset as `mod:<mod id>:<key>`: do not change it once players have saves |
| `name` | at most 16 characters; a text, or one per language (`en-US` required) |
| `description` | at most 90 characters, two lines on the RULES screen (`|` breaks the line) |
| `base` | `2core`, `shingata` or `navi`: the ruleset it starts from (its story, Medals, fixed encounters; `shingata` and `navi` need that pack). `none`: a total conversion; it plays on 2CORE's tables with none of the groups the Expanded adds, and the mod brings the rest |
| `bots` | bot keys of the Expanded's fixed encounters (`data/encounters_new.json`: `core/...`, `shingata/...`, `navi/...`, `binario/...`): every group of each one is added to the base's. Optional with `base: none` and with `medachange` |
| `medachange` | `drive`: [the Drive pays for the Medachange](#medachange-paid-by-the-drive). `gauge`, or left out: the game's own way, a full gauge |

Up to 4 rulesets a mod, 32 bots a ruleset. A save made with a mod's ruleset waits, locked, while the mod is off.

### Medachange paid by the Drive

The game asks for a full Medaforce gauge and a whole action to transform. With `"medachange": "drive"` in the ruleset:

- Transforming is free. It still needs the four parts of the set, none broken.
- It comes in the same action as a Drive: MF, Medachange, then the Drive. The Medabot stays in the form, hit or miss, until
  Change back, which works the same way: the Medabot changes back and uses the part picked.
- Each Drive has its cost, 0 to 80 of the gauge, paid each time it is used. Most cost nothing. The strong ones cost 20, 40 or
  60. The gauge shows how much would go. With less than that the Drive cannot be picked ("MF low").
- Force Bind stops anyone from transforming. A Medabot already in its form stays in it and keeps its Drives.
- Opponents transform about once in four choices, when they have the Medaforce for a Drive. They never pick one they cannot pay.
- Link battles keep the game's own way.
- The attack's scene shows the change, about a second, and then the move. How the Medabot moves in it follows the
  `leg_type` of the form, the mod's own if it gives one. A Drive without that scene (support, or the option that skips
  the battle scenes) shows no change.

`mods_example/drive_medachange` is NAVI with this rule (it needs the Navi pack): copy it to `mods/` to play it. A mod's bot
sets its own costs with `mf` in its [Drives](#medachange-optional).

### `start`: how a new game begins

A ruleset can say how its NEW GAME (and NEW GAME+) begins, instead of the base's opening:

```json
"start": {
  "map": { "area": 2, "x": 7, "y": 5, "dir": "south" },
  "name_entry": true,
  "player_name": "Henry",
  "player_sprite": 1,
  "scene": 205,
  "team": [
    { "bot": "metabee", "medal": "kabuto" },
    { "head": "rokusho", "right_arm": 42, "left_arm": 42, "legs": "binario/metalbeetle", "medal": 0 }
  ],
  "medals": ["kuwagata", 5],
  "parts": ["peppercat", "42/head"]
}
```

| field | meaning |
|---|---|
| `map` | where the player stands: area 0-65534 (0-191 the game's maps, 192 and up the mod's new ones), tile `x`, `y`, `dir` (`north`, `south`, `west`, `east`; default `south`). The base's opening does not play |
| `name_entry` | `true`: the player's name entry opens first, before the field |
| `player_name` | the name it offers (with `name_entry`) or sets (without it); at most 10 characters of the game's font |
| `player_sprite` | the player's field sprite: a field sheet, 0-65534 but 255 (a game's, or a mod's `sheets/NNN.png`, [Field sheets](#field-sheets)). A costume a scene puts on still shows its own |
| `scene` | a scene that runs once the player can walk: a game script, or one the mod replaces in Lua |
| `money` | the wallet, in cents: 0-99999 (`5000` is $50.00). Without it the game's $0 |
| `team` | up to 3 Medabots, already built: `bot` gives its four parts (a bot of the game, or one of the mod's own by its key, `"starfinch"`); `head`, `right_arm`, `left_arm`, `legs` pick part by part (and override `bot`'s). The four parts must share a gender. `medal` is required, a different one for each Medabot. A part of a pack that is off leaves that Medabot out |
| `medals` | Medals more in the Medals list (a start with `team` or `medals` opens with the Medawatch on: B in the field) |
| `parts` | Medaparts more, up to 64 entries: a bot (its four; one of the mod's own by its key too) or one part, `<bot>/head` (`right_arm`, `left_arm`, `legs`) |

A bot is its number, its name as the game writes it (`METABEE`, any case) or a key of the Expanded's plan
(`binario/metalbeetle`). A Medal is its number (0-29) or its name (`kabuto`); a mod's new Medal (030-593,
[New Medals](#new-medals)) is its number only. The game owns each Medal once: one named twice is given once.

Every field is optional. It plays on NEW GAME and NEW GAME+, never on CONTINUE. With a `team`, the story's
"Equip starter parts" command (the lab's delivery) leaves your team as it is. The Medabots Weekly's lecture builds
the Metabee or the Rokusho: the team's first head when it is one of them, else the base's.

## Where a mod plays

The game's six rulesets (EXPANDED, 2CORE, KABUTO, KUWAGATA, SHINGATA, NAVI) are the game as it is: no mod changes
them, on or off. A mod plays:

- in **its own rulesets**, if it has some: its bots, scenes and lines play there and nowhere else;
- in **CUSTOM**, if it has none: CUSTOM is 2CORE with every mod that is on and has no ruleset of its own.

`"applies_to"` in `manifest.json` says exactly where instead: a list of `CUSTOM` and mods' rulesets
(`mod:<mod id>:<key>`), for example `["CUSTOM", "mod:my_story:hard"]`. The game's six are refused.

## Scenes in Lua

A mod with `"api": 2` can replace scenes of the story: the game's own scripts (talks, cutscenes, events), one id
each. The folder:

```
mods/
  my_story/
    manifest.json        "api": 2
    main.lua
    lang/
      en-US/messages.txt
      fr/messages.txt
```

`main.lua` returns a function; the game calls it with the mod once, at start:

```lua
return function(mod)
  mod.scenes:replace(205, function(s)   -- 205: the first talk with Dr. Aki
    s:say_game(0, 23)                   -- a line of the game (bank, id)
    s:say("hello")                      -- a line of the mod (lang/<code>/messages.txt)
    if s:flag(40) then s:say("bye") end
    s:move_player("south", 1)
  end)
end
```

Each call shows or does one thing, and the game's own code runs it, as in the original scene. The Lua decides only
the order and the choices (`if`, loops).

| call | what it does |
|---|---|
| `s:say(key)` | a line of the mod, in the language picked in OPTIONS |
| `s:say_game(bank, id)` | a line of the game (bank 0-15) |
| `s:move_player(dir, steps)` | `north`, `south`, `west`, `east`; 1-60 steps |
| `s:face_player(dir)` | turns the player |
| `s:wait(frames)` | 60 frames a second |
| `s:fade(kind, frames)` | `to_black`, `from_black`, `to_white`, `from_white` |
| `s:goto_event(id)` | ends this scene and starts scene `id` (its own id starts it again from the top) |
| `s:warp(area, x, y, dir)` | the player to tile `x`, `y` of area 0-65534, facing `dir` (default `south`) |
| `s:name_entry()` | opens the player's name entry, as Dr. Aki's first talk does |
| `s:ask([key])` | a Yes/No box (after `key`'s line, if given); `true` when the player picks Yes |
| `s:battle(id, [mode], [post])` | a Robattle (battle 0-65535: the game's 0-245, a mod's from 246; mode and post-battle flags as the game's scripts use them, default 1 and 0); `true` when the player wins |
| `s:flag(id)` / `s:set_flag(id, on)` | a story flag of the game |
| `s:counter([id])` / `s:set_counter(value, [id])` | the counter (0-7) of a scene; this one's when `id` is left out |
| `s:cmd(op, ...)` | a raw command of the game's script, its bytes; not messages (`say`, `say_game`), jumps, yes/no (`ask`) or races |

`mods_example/new_language/main.lua` rebuilds scene 205 with `s:cmd` and the game's lines, and adds its own.

**Lines.** `lang/<code>/messages.txt`, one line each, `key = text`; `#` starts a comment. Each language is its own
folder, and a mod brings only the ones it wants: the game shows the language picked in OPTIONS, then `en-US`, then
the first folder of the mod. The text uses the game's font (its accents included: é è ê à ç ù î ô ...) and codes:
`|` a new line, `||` a new box (the player presses A), `<FB 00 13 00>` raw bytes, such as the face of who speaks.
The Language menu has en-US, es and pt-BR; a mod's other folders (`fr` in the example) are read, checked and kept for
when the game has that language.

**Where scenes play:** where the mod plays ([Where a mod plays](#where-a-mod-plays)); in the game's six rulesets
the game's own scene always plays.

**Two mods on one scene:** the one loaded last plays, and the MODS tab warns on both. **An error in the Lua**
stops the scene where it is (before its first command, the game's own scene plays instead), the player walks
again, and the error (file and line) shows on the MODS tab. A scene has 10 million Lua instructions for each
command; past that it stops with an error, even inside `pcall`. A mod
that does not load (a syntax error, a bad line in `messages.txt`) stays off, with the reason.

The Lua is Lua 5.4 with no access to files or the system: text, tables, math, coroutines and UTF-8.

## Maps

A mod with a ruleset can bring areas of its own in `maps/`. While a save of one of its rulesets is open, the game
reads those areas in place of its own (same ids, 0-191); every other save sees the game's areas. A mod can also
add **new areas, 192-65534** (the game uses all of 0-191): `area_192/` and up (`area_1000/` past 999, no leading
zero past three digits), reached by its warps and scripts like any other. A new area has no game values under it, so its `area.json` names everything the game reads: the six
`"area_NNN"` pieces, `tiles`, `palette`, the three tilemaps (`tilemaps` and `tilemaps1`, `tilemaps2`), `size_8px`,
`song`, `type`, `town_map_place`, `battle_settings` and `encounter_groups` (`animtiles` may be left out). The added
bots' fixed encounters of a ruleset (`encounters_new.json`) cover the game's 192 areas; a mod's `encounters` take
any area.

Past 255 the area's id does not fit the game's byte: the port keeps its high byte in two bytes of the field the game
never reads, also in saves (a save from before reads as its area, 0-255). A warp of `warps.json` takes `to_area` up
to 65534 as is (its `unused` bytes are then the port's); in an `.evt`, `Warp_A`/`Warp_B` take `map_id` up to 65534
(their `unused1`, `unused2` the same); `s:warp` takes the area as is.

```
maps/
  area_002/
    area.json        size, graphics, song, battle settings, and which area's pieces it uses
    collision.txt    one character a tile, its collision value: . 0, # 1, 2-9, then a-z 10-35
    collision.tail   optional, hex bytes after the map
    warps.json       {"warps": [{x, y, to_area, dir, unused: [0, 0], to_x, to_y}], "tail": "ff"}
    exits.json       {"exits": [{x, y, mask, value}], "tail": "..."}
    npcs.json        {"npcs": [{x, y, kind, event, anim, load_order, phases: [..]}], "tail": "..."}
    sprites.json     {"hex": "..."}, or {"sprites": [0, 2, {"sheet": 400}, ...]} (see Field sheets)
    tileanim.json    {"hex": "..."}
  gfx/
    tiles_ABC.lz     LZ77, as the game keeps them (tiles, animtiles, tilemaps)
    palette_ABC.pal  BG colors, 32 bytes a bank
  _exit_messages.json   optional: {"messages": [{"id": 300, "text": "It's my house..."}]}
```

It is the format of the Medabots tools' `data/maps` (`tools/maps_build.py` builds the same bytes). In `area.json`:

| field | what it is |
|---|---|
| `size_8px` | `[width, height]` in 8-pixel tiles: up to 64 each with GBA graphics, 512 with a free tileset (see Free tilesets) |
| `collision`, `tileanim`, `exits`, `warps`, `sprites`, `npcs` | `"area_NNN"`: whose files of the mod the area uses (two areas can share) |
| `tiles`, `animtiles`, `tilemaps`, `palette` | names of files in `maps/gfx/` |
| `tilemaps1`, `tilemaps2` (or `tilemaps_unused`: two names) | the tilemaps of the other two BG layers; left out, the game's of that area id |
| `palette_banks` | BG palette banks the area loads, 1-16 (the game loads 13); the `.pal` must hold them |
| `song`, `type`, `town_map_place` | 0-255 |
| `battle_settings` | 8 numbers |
| `encounter_groups` | the area's random Robattles: 4 battle ids 0-255, rolled 40/30/20/10 (the game's way); or a list of up to 32 `{"battle": 0-65535, "chance": 1-100}`, each its own percent, adding up to 100 |

**Random battles as a list.** `"encounter_groups": [{"battle": 12, "chance": 50}, {"battle": 300, "chance": 30},
{"battle": 301, "chance": 20}]`: each random Robattle of the area is one of them, by its chance. Any id: the game's
battles (0-245) or the mod's `battles/NNN.json` (new ones 246-65535); a battle that is neither stops the mod at load.
The Expanded's extra random bots stay out of such an area; the mod's bots with `encounters` still come in, each by
its own chance.

A field left out keeps the game's value for that area id (a new area, 192 and up, leaves none out). Graphics are always files: an address (`"0x8604534"`)
is refused, since the game's graphics are not at the same place from one build to the next.

**Exit messages.** An exit's `value` is the message shown when the player presses A facing it: any id of
`_exit_messages.json` (0 included) is the mod's, any other value 0-201 the game's own. Up to 54 of the mod's in
one area. The text uses the codes
of [Lines](#scenes-in-lua) (`|`, `||`, `<FB 01 00 00>`).

The mod's areas are built when the game starts, for the mods that are on (`--mod-check` prints
`maps: N areas, S field sheets, K KB`); up to 8 MB for all of them, field sheets included. An error names the area,
the file and the field, and keeps the mod off.

### Free tilesets

An area can draw from a plain picture instead of the GBA's tiles: any colour in any pixel, as many tiles as the
picture holds, no palette banks. Its `area.json` names, in place of `tiles`, `animtiles`, `palette`,
`palette_banks` and `tilemaps_unused` (those are refused next to it):

| field | what it is |
|---|---|
| `tileset_png` | `maps/gfx/NAME.png`: the tiles, 8x8 pixels each, numbered left to right, top to bottom (tile 0 at the top left); the sides multiples of 8 |
| `tilemaps`, `tilemaps1`, `tilemaps2` | `maps/gfx/NAME.tm32`: the three layers (front, middle, ground), all three named |
| `backdrop` | optional, `"#rrggbb"`: what shows under the ground layer's empty cells (black when left out) |
| `animations` | optional, `[[tile, tile, ...], ...]`: animated tiles. The layers use the first tile of a list; it shows the list's tile k at frame k of the area's tile animation (its `tileanim`, stepped as the game steps it) |

A `.tm32` is `TM32`, the width and the height in 8-pixel cells (two 32-bit little-endian numbers, 1-512 each),
then a 32-bit number a cell, row by row: 0 nothing (see-through), otherwise the tile + 1 in bits 0-23 (up to 16
million tiles), bit 30 mirrored left to right, bit 31 upside down. The layers are laid out as the game's (a room
smaller than the screen sits in the middle of a 30x20 layer). A pixel with alpha under 128 is see-through; colours
keep 5 bits a channel. Fades and flashes of the game apply to them as to the game's maps.

A map with a free tileset may be bigger than the GBA's screen (64x64 cells, 512 pixels): `size_8px` and its `.tm32`
layers up to 512x512 cells, 256x256 tiles of 16 pixels (4096 pixels, as RPG Maker's biggest map); its
`collision.txt` has a row of `size_8px[0] / 2` characters per tile row. The camera follows the player over all of
it, in widescreen too. Coordinates in `warps.json`, `npcs.json` and `exits.json` are 16-pixel tiles, 0-254 (255
ends a list). A map with GBA graphics stays at 64 cells a side at most.

### Field sheets

`sheets/NNN.png` is field sheet NNN in the mod's rulesets: the people and objects walking on the field. 000-335 replace
the game's sheets; **336-65534 are new sheets** of the mod (three digits at least, no leading zero past three:
`sheets/005.png`, `sheets/400.png`, `sheets/1200.png`). Sheet 000 is the player's: the name entry's walking boy shows
it too.

- 192x24 pixels: 12 frames of 16x24 side by side, frames 0-2 walking away, 3-5 towards you, 6-11 sideways.
- Indexed with up to 16 colours, index 0 transparent; or RGB(A) with up to 15 opaque colours, alpha 0 transparent.
  Colours keep 5 bits a channel, as on the GBA.
- A PNG without interlacing, of 8 bits a channel, or a palette of 1-8 bits (what image editors save).

It is the format of the Medabots tools' field sheets (`tools/field_sheets.py --png` checks one). A wrong size, too
many colours, a name that is not a number or a file that is not a PNG names the file and keeps the mod off.

**Which sheet a person shows.** An area's `sprites.json` is its list of sheet slots (up to 14): an NPC's `anim`
(bits 4-7) and a script's actor pick a slot, never a sheet. In the game's `"hex"` a slot is a byte, a sheet 1-191 or
one of the game's codes (0 the player's form, C0-CF a sheet by the player's gender, D0-FE one picked by story state).
The list form names any sheet:

```json
{"sprites": [0, 2, 3, {"sheet": 400}, {"sheet": 1200}]}
```

a number is the game's byte (0-254, as in the hex), `{"sheet": N}` the sheet itself (0-65534, but 255, which ends a
list). The GBA build would draw sheet 1 in a `{"sheet": N}` slot. `start.player_sprite` of a ruleset takes any sheet
too ([A ruleset](#a-ruleset)).

A new sheet may have `sheets/NNN.json` next to it: `{"shadow": false}` (no shadow under it; most of the game's people
have one, so the default is `true`) and `"blend"` 0-2 (the draw order kind of the game's sheets: 0 normal, 1 behind,
2 in front). The game's sheets keep their own.

### Portraits

`portraits/NNN.png` is the message portrait of character NNN: the face that opens beside a line with
`<FB side NNN face>` (all in hex: side 00 right, 01 left; `<FB 00 B0 00>` is character 176, face 0). 001-175
replace the game's characters; **176-254 are new ones** of the mod (255 is "no portrait"; 000 stands for the player's,
by the form).

- 64x64 a face, up to 9 faces side by side: 64 to 576 pixels wide, 64 high. A face the picture does not have (face 5
  of a picture of three) shows face 0.
- One set of 16 colours for all its faces, as the sheets: indexed (index 0 transparent) or RGB(A) with up to 15 opaque
  colours.

A wrong size or number names the file and keeps the mod off. `--mod-check` counts them with the sheets
("maps: 0 areas, 2 field sheets, 1 portraits").

## Music

`music/NNN.ogg` (Ogg Vorbis) plays in place of the game's song NNN while a save of one of the mod's rulesets is open;
other rulesets keep the game's songs.

- 001-053 are the game's songs (the Studio lists them by name). 000 is the game's silence, the song it plays to stop
  the music: it is refused.
- **054-254 are new songs**: only an `.ogg` plays them. Give one to an area with `"song": 60` in its `area.json`, or
  play it from a script. 255 is taken (the field's "script song" mark). A new song with no `.ogg` is silence.
- Any sample rate from 8000 to 192000 Hz, mono or stereo; it is played at the sound's 48 kHz and follows the volume
  of the options.
- Loop: the file's `LOOPSTART` and `LOOPLENGTH` (or `LOOPEND`) comments, in samples, as RPG Maker reads them; without
  them the whole song loops. Fades and stops of the game act on the `.ogg` too.
- Other files in `music/` (a readme, the project of the song) are skipped.

A name that is not a number, 000, 255 and up, a file that is not Ogg Vorbis and a `LOOPSTART` past the loop's end
name the file and keep the mod off. `--mod-check` prints `music: N songs`.

To hear a song alone: `meda2recore.exe --song 49 --wav song49.wav --frames 1800 --hidden --mute` writes 30 seconds
of the game's song 49 (no sound effects, no fades); add `--song-mod mods/my_mod` for the mod's `music/049.ogg`. The
Studio's music window plays them this way.

## Robattles

A mod with a ruleset can change the game's Robattles: `battles/NNN.json` is battle NNN (000-65535; `1200.json` past 999), the id the game's
scripts and `s:battle(id)` use, and the one an area's random groups pick. It plays in the mod's rulesets; every other
ruleset keeps the game's. What the file leaves out stays as the game has it.

```json
{
  "message": 9,
  "opponents": [
    {"bot": "starfinch", "level": 42},
    {"bot": 7, "head": 12, "medal": "Kabuto", "rotation": ["head", "head", "charge", "medaforce1"]}
  ]
}
```

| key | what |
|---|---|
| `message` | 0-95: one of the game's 96 opponents: its line before the battle, name and line after (0 is Ikki's own) |
| `speaker` | the mod's own portrait, name and lines (below) |
| `rubberobo` | `true`/`false` (or the byte): the opponent also hands over a Rubberobo Medal |
| `fixed_parts` | `true`/`false`: keep the parts given (on by itself when `opponents` is given; off, the game re-rolls each part) |
| `opponents` | 1 to 3; each starts from the game's opponent in that place (or its first) and changes what it says |
| `opponents[].bot` | a bot of the game (number or name), of the plan (`"x/key"`), or of the mod (its key in `bots/`): all four parts |
| `opponents[].head` `right_arm` `left_arm` `legs` | a part of another bot of the game (number or name), only with a bot of the game |
| `opponents[].medal` | a Medal, 0-593 or its name; a new one (030 on) must be one of the mod's `medals/NNN.json` |
| `opponents[].level` | 1-99: the Medal's level |
| `opponents[].rotation` | 1 to 8 actions the opponent takes in turn: `random`, `head`, `right_arm`, `left_arm`, `charge` (build up Medaforce), `medaforce1`-`medaforce3`, or 0-7; the rest are `random` |
| `opponents[].rotation_loop` | 0-7: after the 8th action the rotation goes on from this one (default 0) |

**The opponent's own lines.** `message` picks one of the game's 96 opponents: its line before the battle, its name on
the plate (and in the battle's messages) and its line after the battle. `speaker` gives the mod's own instead, from
its `lang/<code>/messages.txt` (in the language picked in OPTIONS, else en-US):

```json
"speaker": {"portrait": 180, "face": 2, "name": "rival_name", "before": "rival_hi", "after": "rival_bye", "after_face": 4}
```

| key | what |
|---|---|
| `portrait` | 0-254: the character beside the lines (0-175 the game's, 176-254 the mod's `portraits/`); needed with a line |
| `face`, `after_face` | 0-8: the face before the battle, and after it (default: `face`) |
| `name` | the key of the name on the plate: one line, 17 characters at most (the game's longest) |
| `before`, `after` | the keys of the lines before and after the battle: two lines a box, `\|\|` a new box |

What `speaker` leaves out stays `message`'s. A key the mod has no line for names itself in `--mod-check`
(`battles/250.json: speaker line "rival_hi" is not in the mod's lang/*/messages.txt`).

**New battles.** The game has battles 000-245; 246 up to 65535 are free for a mod's own battles (the game keeps a
battle in one byte: past 255 the port starts it with a command of its own, 0x89, that a script's `Start_Battle 300`
and `s:battle(300)` write by themselves; an area's `encounter_groups` as a list picks any of them). A new battle's file gives
its `opponents`, each with a `bot` (there is no opponent of the game's to start from); what it leaves out is line 4 (the one
most of the game's battles use), no Rubberobo Medal, Medal 0, level 0, the game's AI picking every action. Start one with `s:battle(250)` in a scene, or
the battle command of a script (`--battle 300@+300` tries one). A new battle the mod has no file for plays battle 0 (the log says so).

An action the bot can't take (a broken part, Medaforce not charged) is picked by the game's AI, and a confused bot
always uses the AI. Without `rotation` the opponent keeps the game's. A bot of the mod takes the slot the open save gave it; if the save
has none, that opponent stays the game's. Races keep the game's rivals. `--mod-check` prints `battles: N`; a broken file
names itself (`battles/006.json: opponents[0].bot "nobody" is not a bot of the game nor of the mod`) and keeps the mod off.

## Shops

`shops/NN.json` gives shop NN's stock while the save plays one of the mod's rulesets (as its battles; CUSTOM and the
game's rulesets keep the game's shops). The game's scripts open shops 00-14 (`Open_Shop`, one byte: a shop's stock
changes as the story goes on because the scripts open another shop); 15-255 are new shops, for the mod's own scripts.

```json
{
  "stock": [12, "PEPPERCAT", { "bot": "starfinch", "price": 1234 }],
  "game_stock": false,
  "keeper": 3
}
```

| field | meaning |
|---|---|
| `stock` | the rows, up to 64 (the list scrolls past four): a bot of the game (number or name) or of the mod (its key). The shop sells the part the player picks (head, arms, legs) of that bot. A row is a bot or `{ "bot", "price" }`: `price` in cents, 1-99999 (`1234` shows $12.34); without it the part's own (`buy_price` × 100) |
| `game_stock` | `true`: the game's rows first, then the file's (shops 00-14 only). Default `false`: the file's rows alone |
| `keeper` | the game's shop (0-14) whose shopkeeper greets you. Default: the shop's own; a new shop's is shop 0's |

Bots of the mod with `"shop": [NN]` come after the file's rows when the file keeps the game's stock (or the mod has
no file for that shop). A bot of the mod that the open save gave no slot is left out (the log says so). Selling
is the game's: any part the player owns, at half its price. `--mod-check` prints `shops: N`; a broken file names
itself (`shops/03.json: stock[0] "nobody" is not a bot of the game nor of the mod`) and keeps the mod off.

## Medals

A mod with a ruleset can change the game's 30 Medals: `medals/NNN.json` is Medal NNN (000-029: 000 Kuwagata, 001
Kabuto, 006 Snake, in the order of `constants/medals.h`). It plays in the mod's rulesets; every other ruleset keeps the
game's. What the file leaves out stays as the game has it.

```json
{
  "names": {"en-US": "Viper", "pt-BR": "Víbora"},
  "attribute": 20, "aim": 3, "compatibility": 9,
  "forms": [5, 30, null, null],
  "skills": [6, 0, 6, 0, 0, 0, 6, 0],
  "medaforce": [50, 51, 0]
}
```

| key | what |
|---|---|
| `names` | the Medal's name by language (`en-US` needed; any other by its code), 9 characters at most (the game's longest): the name a new Medal of it gets, and its kind on the screens |
| `attribute` | 0-26: its Attribute (the Ability page; it also sets an opponent's skill levels) |
| `aim` | 0-7: its Aim skill type |
| `compatibility` | 0-10: its compatibility icon |
| `forms` | 4 levels (1-100, or `null` for none), each above the one before, and nothing after a `null`: from each one the Medal's sprite takes its next form |
| `skills` | 8 numbers 0-100: how much each skill grows every 10 levels (a new Medal starts at that step times its level / 10 + 1) |
| `medaforce` | 3 Medaforces 0-51: the ones that open at levels 10, 30 and 60 |
| `evolve` | 1-4 rules: the Medal it becomes on a level-up ([Evolution](#evolution)) |

Numbers are whole numbers. Any other key is refused (`medals/006.json: "atribute" is not a Medal key`), so a typo does
not go unnoticed.

A Medal the player already has keeps the name it was given (a name is the player's once picked). Kuwagata and Kabuto
offer "Rokusho" and "Metabee" when found, as in the game. `--mod-check` prints `medals: N`; a broken file names itself
(`medals/006.json: "attribute" is 0-26`) and keeps the mod off.

### Evolution

`evolve` makes a Medal become another one when it levels up after a won Robattle, as in the later Medarot games:

```json
{"evolve": [
  {"to": 31, "level": 30, "skill": 2, "min": 40},
  {"to": 32, "level": 30}
]}
```

| key | what |
|---|---|
| `to` | the Medal it becomes: a game Medal (0-29) or one of the mod's new ones (it must have its `medals/NNN.json`); not itself |
| `level` | 1-100: the level it must have reached |
| `skill`, `min` | optional, together: skill type 0-7 (Strike, Berserk, Shoot, Aim, Defend, Heal, Support, Interrupt) and the level 0-100 it must have |

At each level-up the rules are checked in order and the first that holds wins, so a list makes branches (a high Shoot
skill one way, any other the other way). A rule whose `to` the player already owns does not hold: the game keeps one
Medal of each kind, so the next rule is tried, and with none left the Medal stays as it is.

The Medal keeps its level, experience, skill levels and the name it was given; its kind, Attribute, Aim,
compatibility, Medaforces, growth from then on and form are the new one's. The level-up scene plays the change (the
old Medal's picture, kind and icon, the flash, the new one's), and the Medabot wearing it wears the new one. Opponents'
Medals don't evolve.

### Medal pictures

`medals/NNN_F.png` is form F of Medal NNN (F 0-4: 0 the Medal as found, 1-4 the form each level of `forms` gives), 64x64;
`medals/NNN_icon.png` is its 16x16 icon (the Medals list, the shop, the name screen). A picture needs no `.json`: the
Medal keeps the rest of its game data.

| | forms the game draws |
|---|---|
| Kuwagata, Kabuto | 5 (0, then levels 10, 30, 60, 100) |
| most Medals | 3 (0, 30, 60) |
| Penguin, Devil, Angel, Dragon, Ninja, Alien | 2 (0, 60) |
| Cat, ?, Botro, ! | 1 |

- A form: up to 15 colours plus transparent (an indexed PNG, index 0 transparent; or RGBA, alpha 0 transparent). The
  colours are the picture's own: the Medal screen, the level-up and the trade draw it with them.
- An icon: up to 15 colours + transparent. In the colours of the game's Medal icons it is drawn as theirs (the bank
  each screen gives icons); with colours of its own the PC draws it in them on every screen (and in their fades). The
  Studio exports a game icon to start from.
- A form the Medal reaches (its `forms`, or the game's) and the game never drew needs its picture:
  `medals/014: form 2 (level 60) has no picture: the game has none, give medals/014_2.png`.
- A file that is neither name (`06_1.png`, `006_5.png`) or the wrong size is refused.

### New Medals

`medals/030.json` to `medals/593.json` are Medals the game doesn't have. They play in the mod's rulesets like its other
Medals: a `start` gives them (`"medals": [30, 31]`, a `team`'s `medal`), and the Medals list grows a tab every 6
(up to 99 tabs; 5 show at a time and slide with the cursor; tabs past 5 only when the list needs them).

```json
{"names": {"en-US": "Caucasus"}, "like": 1, "forms": [18, 36, null, null]}
```

| key | what |
|---|---|
| `names` | required |
| `like` | a game Medal (0-29): the new one starts as a copy of it (Attribute, Aim, compatibility, forms, skills, Medaforces, pictures, icon); the keys the file gives go over that |

Without `like` the file gives every key (`attribute`, `aim`, `compatibility`, `forms`, `skills`, `medaforce`) and its
pictures `NNN_0.png` and `NNN_icon.png` (and one for each form it reaches). Opponents may carry one
(`opponents[].medal`), and the rename service lists them. Not yet: trading one by link.

The save keeps Medals past the game's 30 in the slot file after its 64 KB; a save from before opens with none of them.

## Moves

`anim/seq/<name>.json`: a battle move of the mod's own, the close-up a part plays (`parts.<part>.anim`, a Drive's
`anim`). The format is the one of the game's moves in `../Medabots/data/anim/seq` (read one of those to start from):
one command per line, the name of a `battle_seq_cmd_*` without the prefix and its operands.

```json
{"name": "SHORYUKEN", "ops": [
  ["actor_pose", 0, 0, 1, 2, 0, 2, 1],
  ["wait_pose", 0],
  ["actor_dash", 4],
  ["wait_frames", 26],
  ["wait_pose", 0],
  ["actor_pose", 0, 3, 4, 5, 3, 5, 4],
  ["actor_move", 6, 0, 12],
  ["test_missed"],
  ["branch", 128, 129, 129, 129],
  ["label", 128],
  ["target_pose", 0, 32, 32, 32, 32, 32, 32],
  ["goto", 130],
  ["label", 129],
  ["target_pose", 0, 43, 43, 43, 43, 43, 43],
  ["label", 130],
  ["wait_frames", 14],
  ["actor_move", 6, 16, 12],
  ["wait_frames", 14],
  ["actor_pose", 0, 42, 42, 42, 42, 42, 42],
  ["actor_move", 10, 24, 40],
  ["wait_frames", 6],
  ["wait_pose", 0],
  ["actor_home"],
  ["end"]
]}
```

- `["label", N]` marks a place for `goto` and `branch`: N is one of the labels that skip nothing (128-155 are; 77 values in all, and
  `--mod-check` names a wrong one).
- `["op", N, ...]` is command N by number.
- `actor_move` is (speed 1-31, direction 0-31, frames): direction 0 is up, 8 toward the opponent, 16 down, 24 back;
  speed N moves N/2 pixels a frame. `actor_dash` (speed) runs about 100 pixels to the opponent; a dash and a move are the same
  state of the bot, so each one ends the other: wait for the dash (`wait_frames`) before moving. The height wraps at 256 as on the GBA: a bot left above the top
  shows again at the bottom, so end with `actor_home`, as the game's moves do (the bot back home, standing).
- `actor_pose` and `target_pose` take a delay and six pose lines (left side: head, right arm, left arm; right side:
  head, right arm, left arm); a line is one of the game's, 0-46 (`../Medabots/data/anim/pose_anims.json`), or the name
  of one of the mod's own [poses](#poses): `["actor_pose", 0, 3, "uppercut", 5, 3, "uppercut", 4]`.
- The last command is `end`.

Each move gets a number of its own while the mod is on (60-79, 132-255, 144 for all the mods on), so two mods never
share one. `--mod-check` prints `moves: N`, or the first wrong command with its place (`ops[7]`).

## Poses

`anim/poses/<name>.json`: a pose of the mod's own, which its moves name in the place of a pose line. The format is the one
of the game's in `../Medabots/data/anim/poses`:

```json
{
 "ends": [6, 4, 10],
 "angles": {"core/17": [4000, -20000, -20000], "core/18": [2000, 0, 0]},
 "offsets": {"core/01": [[4, 0], [-2, 3], [0, 0]]}
}
```

- `ends`: how many frames each keyframe takes to arrive (1-255), 1-64 keyframes.
- `angles` and `offsets` have one value per keyframe for each mold that moves. An angle is a turn in 1/65536
  (16384 = a quarter turn clockwise on the left side, which is the one a pose is made for: the right side is mirrored);
  an offset is `[down, right]` in pixels, -128 to 127. A mold not listed goes to its neutral place.
- `core/NN` is a mold of the Medabot's skeleton: 1 the whole body, 2 its upper half, then the pieces of the parts. Each
  kind of head, arm and legs has molds of its own: a head is 7 and 8, 9 and 10, 11 and 12, or 13 alone; a right arm 17
  (shoulder) and 18 (forearm), or 19 alone; a left arm 14 and 15, or 16 alone; legs 20-24, 25-29, 30, 31-35, 36-40, 41-44
  or 45-49. So a pose meant for any Medabot moves each kind; Meda2Studio's pose editor gives the same values to the
  molds that move alike (7, 9 and 11; 20, 31 and 36...). The one-piece arms and heads only shift: the game never turns them.
  50-63 are the molds of the Navi pack's Medabots: those the file leaves out move as the game's molds they are like.
- One pose serves every kind of legs (the game's lines pick one by legs).

The mods on may have 81 poses in all. `--mod-check` prints `poses: N`.

## Scripts

A mod with a ruleset can also replace the game's map scripts (what an NPC, a step or a door runs) with scripts in
text, in `events/`. While a save of one of its rulesets is open, script N is the mod's `events/NNNN.evt`; every other
save runs the game's. A whole scene can also be written in Lua ([Scenes in Lua](#scenes-in-lua)); `.evt` is the
game's own command list, one command a line, the format of the Medabots tools' `data/events`.

```
events/
  _opcodes.json   the command table: names and arguments of each opcode
  0205.evt        script 205 (the file name is the id, 0 to the game's last)
lang/en-US/messages.txt
  7 = Hello from a script!
```

```
; a comment
Switch_Event_Counter @first, @again
first:
Show_Message_A bank=mod, id=7      ; the mod's line 7 (lang/<code>/messages.txt)
End
again:
Show_Message_A bank=0, id=272      ; a line of the game (bank 0-15)
Relative_Long_Jump jump=@first
```

- **The command table** (`_opcodes.json`, `{"opcodes": {"0x01": {"name": "Show_Message_A", "args": [{"name": "bank",
  "type": "EventBank"}, {"name": "id", "type": "Short"}]}}}`) comes with the mod: the game holds no names. A `Short`
  argument is 2 bytes, any other 1. `Direction` takes `north` `south` `west` `east`, `Part` `head` `right` `left`
  `legs`, `Move` `south+3` or `unused`; an argument named `jump`, or of type `Label` (1 byte) or `Label16` (2 bytes),
  takes `@label` (or `@0x0012`, a position in the script). `EventBank` is the line bank as the Medabots tools count it
  (the byte - 2), `TextBank` the byte itself; both take `mod`. Any names will do: opcode `0x2F` is the jump table
  (`Switch_Event_Counter @a, @b`, whatever its name), `0x0B` and `0x0C` the warps (their first argument an area up to
  65534), `0x19` the event id of 2 bytes. Medabots Studio writes its own table (its command names) when it saves a
  script of the mod.
- **Lines:** `bank=mod, id=N` shows the line whose key is the number N in `messages.txt`, in the language picked in
  OPTIONS, then `en-US`, then the first folder of the mod (as `s:say`).
- **Errors** name the file and the line (`events/0205.evt:2: unknown command Foo`) and keep the mod off: an unknown
  command or label, an argument out of order or out of range, a short jump past 255 bytes, a script over 16 KB, an id
  past the game's last, `bank=mod` in a mod with no lines.

`--mod-check` prints `events: N scripts, K KB`.

## Turning mods on and off

Options, tab MODS: one row per folder in `mods/`, ON / OFF with left / right (or A); a mod with an error is grey,
with the error in the message box. The choice is saved in `options.ini` (`mods = my_mod,other_mod`, in load order)
and works from the next start. With no `mods` line every mod in the folder is on. A mod taken out of the folder
keeps its place in the line, so it comes back as it was. The tab lists up to 200 mods.

## Saves

There are 1672 bot slots for mods (the game's bots, then the mods', up to 2000). The first time a save meets a mod
bot it gets a slot, and the save keeps which bot is in which slot. A mod that is taken out (or turned off) keeps its
slots and its parts in the save; its parts are hidden until it comes back. A mod whose new bots do not all fit (no
free slot, or the save's slot map full) gets none: it stays off for that save, with the reason on the MODS tab. A part a team Medabot wears is not hidden: until the mod comes back it
works as the part of the bot's `base` (its name, stats and look). A NEW GAME+ takes the finished save's slots
with its parts. Do not reuse a bot's key for another bot.

A save of one of the game's six rulesets made with mod bots on an earlier version keeps their parts, hidden the same way: mods
no longer play there, and a save keeps its ruleset (a NEW GAME+ too). To play with mods, start a CUSTOM game.

The save is the 64 KB "big save". An 8 KB save of the Expanded opens and is converted (the old file is kept as
`.8k`). The other way, a PC save back to 8 KB for the GBA, is not there yet.

## Trying a map

```
meda2recore.exe --mods <the folder that holds my_mod> --playtest mod:my_mod:<ruleset>@AREA,X,Y
```

starts a new game of that ruleset straight on area `AREA`, tile `X`, `Y` (16 px from the map's corner), with the
ruleset's team, name and player sprite, but no name entry and no opening scene. Its saves go to `playtest/` of the
game's data folder, never to your slots. The Medabots Studio's Play button runs this on the map you are editing.

Add `--battle N@+300` to go straight into Robattle N five seconds after that new game starts, with the ruleset's
team (and the mod's `battles/NNN.json`, if it has one): the Studio's "Fight it now" in the Robattles window.

## Checking a mod

```
meda2recore.exe --mod-check mods/my_mod
```

prints `ok: N bots, N rulesets, N scenes, N lines` or the first error, for example:

| message | what to do |
|---|---|
| `manifest.json missing` / `manifest.json: version missing` | add the file / field |
| `bots/x.json: invalid JSON at line 3` | a comma or quote out of place on that line |
| `bots/x.json: base "Y" is not a bot of the game` | the base's English name or number |
| `bots/x.json: head.technique 99 out of range 0-70` | the tables above |
| `bots/x.json: names.en-US.head is longer than 14 characters` | shorten it |
| `bots/x.json: "★" is not in the pt-BR font` | a character the game cannot draw |
| `bots/x.json: key repeated` | two file names that give the same key (`Big-Bot.json`, `big_bot.json`) |
| `manifest.json: id "x" is also the id of other_folder` | ids must be unique |
| `main.lua:4: ...` | the Lua error on that line |
| `lang/fr/messages.txt:2: a line is key = text` | the line needs ` = ` |
| `main.lua needs "api": 2 in manifest.json` | set the api |

The game itself shows the same message on the MODS tab and starts without that mod.
