# Medabots (GBA) battle mechanics: how the game really calculates

Read in the battle code of Meda2 ReCore (the Rokusho USA decompilation, identical to the original game), December 2026.
The numbers in the tables come from the ROM.
Portuguese version: [BATTLE_MECHANICS.pt-BR.md](BATTLE_MECHANICS.pt-BR.md).

Where the text says **read in the code**, the rule is in the C source, but nobody has measured it in a battle. The rest
was checked.

Names as they appear in the USA game:
- Skill types: **Strike, Berserk, Shoot, Aim Shot**, Defend, Heal, Support, Interrupt.
- Part stats: SUCCESS (Rate of Success, ROS), POWER, ARMOR, CHARGE (CRG), RADIATION (RAD).
- Leg stats: PROPULSION, EVASION, DEFENSE, PROXIMITY, REMOTENESS.

---

## 1. The summary on one screen

1. Every action calculates a **success value**: the part, the Medal, the legs and a little luck.
2. The target tries to **evade**. Evasion uses its Medal level, its compatibility, the EVASION of its legs and luck.
   Whatever it evades is subtracted from the success value.
3. If any success is left, the target tries to **defend**. Defense uses the level, the compatibility, the DEFENSE of
   the legs and luck. Defending takes more off the success value and sends the hit to the most intact part, never the head.
4. **Damage = part POWER + ¼ of the success left over** + some bonuses.
5. If the success value is **much larger** than the evasion or the defense, it is a **critical hit**: it skips evasion
   and defense and takes the full success value into the damage.

That is why the Medal counts twice, in success and in damage: every 4 points of success left over become 1 point of damage.

Luck is small everywhere (0 to 7). Most of the result is fixed by the stats, which is why the same part can miss the
same Medabot every time.

---

## 2. Success (the attacker)

```
success = part SUCCESS
        + compatibility × (how many of the 4 parts share the Medal's attribute)
        + luck (0 to 7)
        + the Medal's skill level in the part's type (Strike, Berserk, Shoot or Aim Shot)
        + leg PROXIMITY (Strike, Berserk, Defend, Heal)
          or leg REMOTENESS (Shoot, Aim Shot, Support, Interrupt)
        + extras
```

The extras:
- **Break and Press:** the part's SUCCESS counts twice. This is the "doubles your success rate" of the help text.
- **Anti-Air against Air legs, Anti-Sea against Sea legs:** adds 16 times the part's SUCCESS.
- **Scout** on your own team adds; **Conceal** on the target subtracts.
- Intact **Strengthen** parts add their SUCCESS.
- **Bug and Virus** on the attacker subtract.

### Scout and Conceal: how much they add

Both use the usual formula of the support techniques:

```
value = (¼ of the Scout/Conceal success + part POWER) ÷ the part's divisor   (minimum 1)
```

The success here is the one from section 2 for the Scout/Conceal part itself: its SUCCESS, compatibility, luck, the
Medal's **Support** skill and the legs' **REMOTENESS**. A high-level Medal, with a high Support skill, makes a much
bigger Scout.

- **Scout:** the value goes into a bonus for the **whole team** and is added to the success of **every attack** the
  team makes.
  - **It stacks:** each Scout adds again, up to a cap of **160**.
  - **It has no duration** in the code: it stays until the end of the battle. It only goes down with the enemy's Spy
    Game Medaforce (which also adds the same value to the user's team).
  - It does not count for healing, guarding or the other support techniques: only for attack success.
  - The help text says "Power", but POWER does not change. Damage only goes up through ¼ of the extra success.
- **Conceal:** the value goes to the user only. It is subtracted from the success of **every attack against it**.
  - It also stacks, up to **120**.
  - It is gone when that Medabot stops functioning.

Why "after 1 Scout it always hits, after 3 it is always critical": the bonus is added before evasion. A +30 Scout
already covers the evasion of many targets; with 3 of them, the success value passes evasion × 2 (Aim Shot), × 4
(Strike) or × 8 (Shoot, Berserk) and becomes a critical (section 4). Example with made-up numbers: Scout success 80 and
POWER 10, divisor 1 → (20 + 10) ÷ 1 = **+30** per Scout.

**Read in the code**, not measured in a battle: this whole subsection.

The same calculation is used for **Heal, Defend and Support**. In those actions the success value becomes the amount:
how much is healed, how much the guard absorbs. See section 6.

### Compatibility: what it is and how much it is worth

- A Medal has an **attribute** (Grapple, Shoot, Optic, Bomb, Gravity...) and a **compatibility** number.
- Each of the **4 parts** (head, arms and legs) has a class. For each part with the same class as the Medal, the
  compatibility number is added **once**.
- Values from the ROM:

| Compatibility | Medals | Maximum with all 4 parts |
|---|---|---|
| 4 | Kuwagata, Kabuto | +16 |
| 5 | Unicorn, Knight, Mermaid, Penguin | +20 |
| 6 | Mouse | +24 |
| 7 | Tortoise, Jellyfish, Bear, Spider, Snake, Queen, Squid, Phoenix, Bat, Kappa, Rabbit, Dragon, Ninja | +28 |
| 8 | Monkey | +32 |
| 9 | Alien | +36 |
| 10 | Ghost, Chameleon, Devil, Angel | +40 |
| 0 | Cat, ?, Botro, ! | nothing |

- Compatibility counts in **every action** and for **any type**, including a type the Medal is weak at.
- It also counts **on defense**: in the evasion and in the defense of the Medabot using it (section 3). A Medabot with
  a matching set hits more often and is harder to hit.

### Medal skill × compatibility

The skill for the part's type always counts, with or without compatibility. The numbers show:
- **Early on,** skills are low (6 to 10) and full compatibility (+16 to +40) is worth as much as the skill or more.
  That is when it decides battles.
- **Later,** skills pass 50 and reach 100, and the +16 of Kabuto and Kuwagata becomes a detail.
- **Hard attacks**, with low SUCCESS, depend more on everything that adds up, and compatibility is one of the few
  fixed bonuses.
- **The exception:** for compatibility-10 Medals (Ghost, Chameleon, Devil, Angel), +40 is worth 40 skill levels
  **and** 40 points of evasion and defense. There the difference lasts the whole game.

Example, a Rifle with SUCCESS 40 and legs with REMOTENESS 20:

| Situation | No compatibility | Kabuto with 4 parts (+16) | Compatibility-10 Medal with 4 parts (+40) |
|---|---|---|---|
| Shoot skill 10 (early) | ~73 | ~89 (+22%) | ~113 (+55%) |
| Shoot skill 80 | ~143 | ~159 (+11%) | ~183 (+28%) |
| Extra damage (¼ of success) | 0 | up to +4 | up to +10 |

### How skills grow

- **The player's:** every time the Medabot acts with a part of a type, that type gains 1 experience point. Every 8
  points, the skill goes up 1 level (maximum 100). Only the type used goes up. **Read in the code:** growth stops when
  the **Medal** reaches level 100.
- **A new Medal:** starts with each type's step + step × (level ÷ 10). Kabuto at level 1, for example, has Shoot 10,
  Aim Shot 10, Defend 6, Support 6 and the rest 0.
- **Enemies'** skills do not grow with use: they are the attribute base × (Medal level ÷ 2), at most 100. A level-20
  enemy with base 10 is already at 100. That is why they hit so much more later in the game.
- **Medal level** goes up with the sum of the "experience" of the parts of the defeated enemies. It is at most
  **1 level per battle**, and the next level needs (level + 1) × 100.

---

## 3. Evasion and defense (the target)

The target makes two attempts, in this order.

### 3.1 Evasion

```
evasion = Medal level + compatibility × matching parts + luck (0 to 7) + leg EVASION
          (− 8 if the Medabot can still defend)
```

- **Critical hit:** if the success value is more than the evasion times the multiplier below, the hit goes in clean
  (section 4).
- Otherwise, the success value **loses the evasion**. If it reaches 0, **the attack missed**.
- **Missile and Napalm never miss**, even with the success value at zero ("100% hit rate"). They hit with POWER only.

### 3.2 Defense

Comes after evasion, if the attack did not miss:

```
defense = Medal level + compatibility × matching parts + luck (0 to 7) + leg DEFENSE
          (− 8 if the Medabot can still evade)
```

- It also has a critical hit, with the same multipliers.
- Otherwise, **it only defends if the defense is more than 31**. When it defends, the success value loses the defense
  and the hit goes to the **part with the most armor** among the arms and legs. The head is hit only if it is the
  only intact part.
- With a low level and low-DEFENSE legs, the Medabot almost never reaches 31: it **does not defend**.

### 3.3 What blocks evasion and defense

After acting, the Medabot is "committed" until its **next action**. **Read in the code:**

| The Medabot attacked with | Can evade? | Can defend? |
|---|---|---|
| Strike | yes | **no** |
| Berserk | **no** | **no** |
| Shoot | yes | yes |
| Aim Shot | **no** | yes |

Also blocking:
- **Thunder and Freeze** (stopped): cannot evade or defend.
- **No Escape:** cannot evade.
- **No Defense:** cannot defend.

**A Medabot that can neither evade nor defend takes a critical hit from anything that connects.** That is the price of
Berserk and of standing still.

The "−8" in the formulas is the other side of the same rule: a Medabot that can still do both loses 8 on each.

---

## 4. Critical hit (the "clean hit")

Happens when the success value is more than the evasion (or the defense) multiplied by:

| Attack type | Multiplier | In practice |
|---|---|---|
| Anti-Air / Anti-Sea on the right target | ×1 | if it gets past, it is critical |
| **Aim Shot** | ×2 | easy critical: it is what Aim Shot is for |
| **Strike** | ×4 | |
| **Berserk, Shoot** (and the rest) | ×8 | rare critical, except against a committed target |

On a critical, the screen shows the critical effect, the attack **skips evasion and defense** and the **full success
value** goes into the damage (¼ of it).

---

## 5. Damage

```
damage = part POWER
       + ¼ of the success left over (after evasion and defense)
       + the attacker's support bonuses (general power; close range for Strike/Berserk; long range for Shoot/Aim Shot)
       + half the leg PROPULSION (Berserk only)
       + POWER again (Laser and Beam: "doubles your power")
       + POWER of intact Strengthen parts
       − the target's protection (Iron Wall etc.)
       − the guard (if an ally defended with Defend; section 6)
```

Then:
- Damage of 2 or less gets 0 to 3 of luck.
- Some parts divide the damage by their own number, minimum 1.
- Damage comes off the **ARMOR of the part hit**. A part at 0 armor breaks. **A broken head deactivates the Medabot.**

**Which part is hit**, if nobody chose (ROM table, in eighths):

| Intact parts | Head | Right arm | Left arm | Legs |
|---|---|---|---|---|
| All | 1/8 | 2/8 | 2/8 | 3/8 |
| No legs | 2/8 | 3/8 | 3/8 | — |
| One arm gone | 1/8 | 3/8 (the one left) | | 4/8 |
| Only head and legs | 3/8 | — | — | 5/8 |
| Only head and one arm | 4/8 | 4/8 | | — |

### Chain reaction (◎)

- With chain reaction, if the damage is more than the part's armor, **the rest falls on another random part**, and so on.
- Missile and Napalm have it ("chain reaction damage").
- In the Bomb Form (Medaforce) the rest gains +10 on each part.
- Without chain reaction, damage beyond the armor is lost.

---

## 6. Team defense: Defence, Full Block, Half Block, CntrAttk

### Guard (Defence, Full Block, Half Block)

- The Medabot that uses one of these is **on guard until its next action**.
- When an **ally** is attacked, the guard steps in and takes the hit instead. The guard never protects itself.
- The guard part must be intact, and the guard cannot be under No Defense.
- **Guard value** = (¼ of the guard action's success + part POWER), divided by the part's number. It uses the Medal's
  **Defend** skill.

| Technique | What it does to the attack |
|---|---|
| **Defence** | the damage loses the guard value |
| **Half Block** | cancels the attack if the damage is **less** than the guard value; otherwise the full damage goes in |
| **Full Block** | cancels the whole attack |

### Counterattack (CntrAttk)

- The Medabot stays in stance until its next action, and the attack goes to the CntrAttk part.
- If the damage is **more** than its value, it sends the attack back to the attacker.

---

## 7. Speed (who acts first)

- Each Medabot has a **delay** from 0 to 31. Every frame it moves **32 − delay**: delay 0 = top speed, delay 31 =
  almost stopped.
- The delay is recalculated all the time.

**What adds to the delay:**
- **The chosen action:** the arm's CHARGE on the way out and its RADIATION on the way back. The head is a fixed 6 and
  Medaforce, 12.
- **Broken legs:** +6. Broken, they also have half of every stat.
- **The field** (table below).
- **Wave, Hold and Drain Chrg:** + the strength of the status.

**What takes off the delay:**
- **Medal level ÷ 10:** level 50 takes off 5.
- **Leg PROPULSION ÷ 20:** 60 propulsion takes off 3.
- **Time** (sped up): the strength of the status.
- **Intact Accel Chrg parts:** their POWER.

**Field** (delay by leg type):

| Legs | Good (0) | Average (6) | 10 | Bad (12) | Very bad (14/18) |
|---|---|---|---|---|---|
| Air | Desert | Wilderness | — | Rock to Inside | Seashore / Water |
| Float | — | Desert, Valley, Woods, Inside, Water | Wilderness, Rock, Plain, Street, Seashore | — | — |
| Multi-Legged | Valley | Rock | — | the others | Street / Inside |
| Two-Legged | Woods | Valley, Plain, Inside | Rock, Street | — | Wilderness, Desert, Seashore, Water |
| Wheels | Inside | Desert, Street | Wilderness | — | Rock, Valley, Plain, Woods, Seashore, Water |
| Tank | — | — | — | all | — |
| Sea | Water | Seashore | — | the others | Wilderness / Desert |

Field ids (names as in the USA battle screen): 0 Wilderness, 1 Desert, 2 Rock, 3 Valley, 4 Plain, 5 Woods, 6 Street,
7 Inside, 8 Seashore, 9 Water; field 10 gives 0 for everyone. The leg help texts use other names for the same fields
(for example "Grasslands & Forest" for Two-Legged).

The Tank is "not influenced by any fields": it is always 12, neither good nor bad.

### 7.1 Charge and Radiation: there and back

Nobody has a "turn". Each Medabot always runs the same cycle:

1. **Picks the action** standing on its home line.
2. **Out (CHARGE):** moves to the action line, in the middle. On arrival, it acts right away.
3. **Back (RADIATION):** moves back home. Only there does it pick the next action.

**Radiation is the cooldown**: the same kind of number, with the name from the part screen (RADIATION).

**How long each leg of the trip takes**
- The distance is the same for everyone: 64 pixels, both ways.
- Every frame the Medabot moves (32 − delay) sixteenths of a pixel. One leg takes **1024 ÷ (32 − delay)** frames
  (60 frames = 1 second):

| Delay | Frames per leg | Approx. |
|---|---|---|
| 0 | 32 | 0.5 s |
| 8 | 43 | 0.7 s |
| 16 | 64 | 1.1 s |
| 24 | 128 | 2.1 s |
| 28 | 256 | 4.3 s |
| 31 | 1024 | 17 s |

The curve is not a straight line: the last points of delay weigh much more than the first. Taking 4 delay off a slow
Medabot (28 → 24) halves the trip; on a fast one (8 → 4) it barely changes.

**What goes into each leg**
- **Arm:** on the way out it adds the part's CHARGE; on the way back, its RADIATION. A part can be fast going out and
  slow coming back, or the other way around.
- **Head:** 6 on both legs, whatever the part.
- **Medaforce:** 12 on both legs.
- **Chosen part broken on the way:** the action stops adding (the Medabot gets faster, but has nothing left to do with it).
- Everything else in the list above (field, legs, level, propulsion, status) counts the same on both legs.
- The delay is recalculated every frame and always stays between 0 and 31: if the sum goes past 31, the excess is
  lost; if the reductions are larger than the sum, it stops at 0.

Example (made-up numbers): a part with charge 10 and radiation 4, Two-Legged legs on a Street (+10), Medal level 20
(−2), propulsion 40 (−2).
- Out: 10 + 10 − 2 − 2 = 16 → 64 frames.
- Back: 4 + 10 − 2 − 2 = 10 → 47 frames.

**The charge techniques**
- **Boost Chrg** (the "Time" attribute): puts a bonus on the target that **takes off** delay on both legs.
- **Drain Chrg:** puts a weight on the target that **adds** delay; the user gains the same value as a bonus (it steals
  the speed).
- In both, the size is (success ÷ 4 + POWER) ÷ the part's divisor, from 1 to 99. The duration comes from the success
  value: it loses 4 every 32 frames, so it lasts about success × 8 frames.
- **Rapid Chrg:** the target runs straight to the next line (the action line if it was going out; home if it was
  coming back) with the rest of the battle paused. In practice, it skips that whole leg.
- **Accel Chrg:** passive. While the part is intact, it takes its POWER off the delay, on both legs.
- The target's Stability blocks Boost and Drain Chrg; Drain Chrg also fails if the user has Stability.

Read in the code, not measured in a battle: Rapid Chrg pausing the rest of the battle while the target runs, and Accel
Chrg being passive technique 0x28.

### 7.2 Uses (head only)

- The head has no CHARGE or RADIATION (it is a fixed 6 both ways). Instead it has **USES**: how many times it can act
  **in one battle**.
- The counter refills at the start of each battle. It does not carry over from one battle to the next.
- A use is spent **when the head acts**, in the middle, not when the action is chosen.
  - With 0 uses, the menu does not let you pick the head.
  - If the uses run out on the way out (from an enemy's Use Drain, for example), the Medabot reaches the middle, does
    not act and goes back: the whole trip is wasted.
- A head with a passive action (one that works just by being equipped) does not spend uses.
- **Use Drain:** takes uses from the target's head and gives them to the user. The amount is (success ÷ 4 + POWER) ÷
  the part's divisor; the receiver does not go past its own maximum. It fails if the target's head is already at 0.
- A recovery Medaforce gives head uses back to allies, also up to each one's maximum.
- The Use Drain AI only targets Medabots whose head still has uses.

---

## 8. Medaforce

- **The gauge fills up to 80:**
  - being hit: +20 (+40 with the Medal's Medaforce Up ability);
  - using Charge MF: half the gauge (the whole gauge with Medaforce Up).
- **When it can be used:**
  - the 1st Medaforce, always;
  - the 2nd, with the Medal at **level 30**;
  - the 3rd, with the Medal at **level 60**;
  - all of them only with a **full gauge**.
- **Medaforce success** uses the Medal's skill in that Medaforce's type.

---

## 9. In short, by topic

- **Success:** "The part says how well it hits; the Medal says how well you know that type of attack. The legs help:
  PROXIMITY for close attacks, REMOTENESS for shooting."
- **Compatibility:** "Each part with the same attribute as the Medal adds its compatibility. It counts for attacking
  and for getting away. Early on it makes a big difference; with an experienced Medal, less, except for high-compatibility
  Medals."
- **Skill:** "Use the type of attack you want to improve: every 8 uses, it goes up a level."
- **Evasion × defense:** "First the Medabot tries to get out of the way; whatever it could not dodge, it tries to block.
  Blocking sends the hit to the most intact part, never the head."
- **Committing:** "A Medabot that hits with Strike cannot defend until it acts again. With Aim Shot, it cannot evade.
  With Berserk, neither, and any hit that connects becomes a critical."
- **Critical:** "If you hit much better than the other one can dodge, the attack goes in clean. Aim Shot does that much
  more easily."
- **Damage:** "Damage is the part's power plus a quarter of the success left over. Hitting well is also hitting hard."
- **Laser/Beam, Break/Press, Missile/Napalm:** "Laser and Beam double the power; Break and Press double the accuracy;
  Missile and Napalm always hit and pass the damage on."
- **Guard:** "Defence reduces the hit on an ally; Half Block only stops weak attacks; Full Block stops everything. The
  guard stays ready until it acts again."
- **Speed:** "Legs with more propulsion and a high-level Medal get there first. The right field for the legs makes a big
  difference."
- **Medaforce:** "Getting hit fills the Medaforce. The second Medaforce opens at Medal level 30; the third, at 60."
- **Scout:** "Each Scout makes the whole team more accurate until the end of the battle, and they add up. Three in a row
  and even a hard attack becomes a critical."
- **Conceal:** "Conceal only protects the one who used it: it gets harder to hit for as long as it stays up."
- **Enemy level:** "Enemies with a high-level Medal already come with their skills maxed out. It is not just the parts
  that change."

---

**Charge and radiation**
- "Nobody waits for their turn: each Medabot goes to the middle, acts and comes back home."
- "CHARGE is the time going out; RADIATION, the time coming back. The way back is when it cools down."
- "On a slow Medabot, every point of charge less makes a big difference; on a fast one, almost none."

**Uses**
- "The head is powerful, but it has few uses per battle. Save it for when it counts."
- "A use is only spent when the head acts. If someone steals the uses on the way, the trip was for nothing."

## Where it is in the code (Meda2 ReCore)

Paths are inside [`source/`](../source/SOURCE.md).

| Topic | File / function |
|---|---|
| Success | `src/battle/combat_helpers.c` `calc_battle_action_speed`, `src/battle/action_calc.c` `battle_calc_attack_success` |
| Scout, Conceal | `src/battle/support_skills.c` `scout_apply_bonus` (cap 0xA0), `conceal_apply_evasion` (cap 0x78); value in `skill_helpers.c` `calc_battle_stat_ratio`; Spy Game in `medaforce_effects.c` `medaforce_spy_game_apply_bonus` |
| Charge, radiation, delay | `src/battle/bot_movement.c` `bot_calc_move_delay`, `battle_bot_move`; techniques in `src/battle/support_skills.c` |
| Compatibility | `combat_helpers.c` `calc_bot_matching_part_power` |
| Evasion, defense, critical | `action_calc.c` `battle_calculate_turn_speed`, `battle_process_speed_and_action`, `battle_calculate_damage_modifier` |
| What blocks evasion/defense | `src/battle/action_script.c` opcodes 0x0B and 0x0E |
| Damage, Half/Full Block, CntrAttk | `action_script.c` `script_op_calc_damage`, opcodes 0x15 to 0x18 |
| Guard / heal value | `src/battle/skill_helpers.c` `calc_battle_stat_ratio`, `src/battle/defend_heal_skills.c` `defence_apply` |
| Chain reaction | `src/battle/action_steps.c` `attack_hit_check_carry_over` |
| Speed and field | `src/battle/bot_movement.c`; table `gTerrainMoveDelays` (ROM 0x3C4C10) |
| Part roll | `gRandomPartByIntactClass` (ROM 0x3AF330) |
| Skills and level | `src/battle/battle_sprites.c` `increment_medal_skill_level`, `src/inventory/inventory.c` `medal_add_by_id`, `src/battle/prebattle.c` `battle_check_medal_level_up`, `src/battle/battle_bots.c` (enemies) |
| Medaforce | `src/battle/closeup_scene.c` `charge_target_medaforce`, `src/battle/action_phase.c` |
