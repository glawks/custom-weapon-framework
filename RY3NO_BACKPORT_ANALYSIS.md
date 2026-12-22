# RY3NO and RYNOCIRATOR: source analysis

What RAC3's weapon does, read from the decompiled source. RAC3 code is reference material: nothing here
assumes it compiles or links into RAC2.

- **Commit investigated:** rac3-decomp `47fb84943843a1c4fea0b561e1eefd39821703c0`, the commit OpenRAC
  `develop` (`84a214383bff9678e55260438e634ec9bcc81d17`) pins as `games/rac3/decomp`.
- The head of `master` (`9b14e72dee944e3d9572b195343f296e87c4a5e9`, the same on git.openrac.dev and GitHub) is
  2 commits newer. The RY3NO source files are
  identical in both.
- RAC2 comparison: rac2-decomp `c1fb081688751afe993a2d6053631d5cc4573e1b` (OpenRAC's pin).

Symbols are PAL addresses. Tick counts are PAL (50 Hz); most NTSC-U counts are 6/5 of them. Readable names
come from `include/names.h`, and the project marks them "descriptive": they are not Insomniac's names.
Paths are under `src/levels/shared/` unless given.

## 1. One weapon, five versions

RY3NO is item **0x97 (151)**. Its current version row is `D_L01_002C5600[D_001425C0[0x97]]`
(`include/structs/weapon.h`, 0xF0 bytes), whose `level` is 0 to 4 for V1 to V5. V5 is the RYNOCIRATOR.
`weapon_level_up` (`func_L01_00418C90`) moves to the next row. There is no separate item or update function
for V5: the code branches on `level >= 4`. **So the RYNOCIRATOR is an upgrade of the same weapon in RAC3.**

| | V1 | V2 | V3 | V4 | V5 RYNOCIRATOR |
|---|---|---|---|---|---|
| Max ammo (OpenRAC `save_edit_rac3.rs`) | 25 | 30 | 35 | 40 | 50 |
| Missiles per shot | 8 | 16 | 16 | 16 | 16 |
| Ammo per shot | 1 | 1 | 1 | 1 | 1 |
| Seconds between shots | 1/rate | 1.3/rate | 1.3/rate | 1.3/rate | 1.3/rate |
| Missile code | v1 | v2 | v2 | v2 | v2, untargeted |
| Orange puffs | no | no | yes | yes | yes |
| Lock-on markers | yes | yes | yes | yes | no |
| Missile blast radius | 4 | 4 | 4 | 4 | 1 |
| Screen-wide strike | no | no | no | no | yes |

`rate` (`shots_per_second`), shot speed, damage, splash, XP steps and prices are disc data, not in the repo.

## 2. Source map

| Part | Function | File:line |
|---|---|---|
| Held weapon (classes 0x1871, 0x1DE1) | `ryno_update` `func_L01_00381720` | `L01_0037EFC8.c:1258` |
| Screen warp, muzzle smoke | `ryno_warp` `func_L01_00382500`, `ryno_muzzle_smoke` `func_L01_00382890` | `L01_0037EFC8.c:1695`, `:1782` |
| V1 missile spawn (class 0x1873) | `func_L01_00383FB8` | `L01_0037EFC8.c` |
| V1 missile update | `ryno_missile_update` `func_L01_00384518` | `L01_0037EFC8.c:2514` |
| V1 blast | `ryno_missile_blast` `func_L01_00384E68` | `L01_0037EFC8.c:2810` |
| V2+ missile spawn (class 0x1DCE) | `func_L01_003DCAA0` | `L01_003D9510.c` |
| V2+ missile update | `ryno_missile_v2_update` `func_L01_003DD0F8` | `L01_003D9510.c:1630` |
| V2+ blast | `ryno_seeker_blast` `func_L01_003DDDA8` | `L01_003D9510.c:1985` |
| V2+ burst, puffs, tail | `func_L01_003DD9C8`, `func_L01_003DE1D8`, `func_L01_003DE488`, `func_L01_003DE510` | `L01_003D9510.c:1935`, `:2111`, `:2177`, `:2198` |
| V5 strike (class 0x1DF6) | `ryno_sun_spawn` `func_L01_003DEFE8`, `ryno_sun_update` `func_L01_003DF1B0` | `L01_003D9510.c:2476`, `:2521` |
| V5 rays and flash | `func_L01_003DF620`, `func_L01_003DF558` | `L01_003D9510.c:2641`, `:2620` |

NTSC-U: several functions share the C exactly (`config/us/map.tsv`). `ryno_update`, the V2 spawn and
`ryno_sun_update` have their own versions, `src/us/levels/func_L01_003805B0.c`, `func_L01_003DAEA8.c` and
`func_L01_003DD558.c`.

**Shared RAC3 systems it calls:** `gun_aim_target` `func_L01_004501E8` (targeting), `target_claim`
`func_L01_004C81F0` and `target_next_unclaimed` `func_L01_004C83D0` (`L01_004C6618.c:826`, `:907`),
`damage_queue` `func_L01_00446978`, `blast_damage_apply` `func_L01_00447718`, `death_list_add`
`func_L01_00315900`, `explosion_spawn` `func_L01_003303B8`, `ammo_use` / `ammo_get`, line query
`func_003D3CB0`, ball query `func_003D4D00`, `moby_spawn` `func_003C24B0`, sound, light, particle and marker
calls. **RY3NO-specific:** the functions in the table.

## 3. Behaviour

### 3.1 Firing (`ryno_update`)
1. The hero enters state 0x1D, which has a 33-tick ready delay (inferred to be the aiming stance).
2. Fires while the button is held, the weapon has been held for 19 ticks, the gun is not mid-animation, the
   rate countdown is zero and there is ammo.
3. All 8 or 16 missiles are spawned **in the same tick**, for **one** ammo in total. There is no spread of
   launch time at V1. From V2 each missile waits a random 0 to 30 frames.
4. Sounds: gun sound 1 at V1 and 3 from V2, plus class 500 sound 1 on the hero at V5, sound 2 when empty.
5. Effects: smoke and embers, a light of radius 8 fading over 12 ticks, a screen warp for 8.

### 3.2 Target acquisition (`gun_aim_target`)
- Candidates are living, targetable enemies, within 48 units (60 at V5, 20 in one special level mode).
- V1 to V4: a cone, 45 degrees half-angle near, narrowing to 25 far. V5: effectively all around.
- Score is yaw, pitch and distance weighted. The best is first in the list. Up to 8 targets at V1, 16 later.
- Before the list is used, a breakable object within 1 unit in front of the muzzle becomes the **first**
  missile's target.

### 3.3 Several targets
Each missile takes the first target not yet claimed. A claim lasts 17 ticks. When all are claimed, the one
whose claim ends soonest is taken again. With one enemy, all missiles go to it. With none, they fly straight.

### 3.4 Missile flight (`ryno_missile_update`)
The missile does **not** steer continuously:
- It is aimed at its target at launch and flies at constant speed along that direction, in a corkscrew
  (random turn of 4 to 10 degrees and random spin).
- Within **5 units** of its target it is also pulled straight at it, at its own speed each tick.
- If the target dies or becomes invalid, it is dropped and the missile flies on. It never picks a new one.
- Speed is `shot_speed * 0.02` per PAL tick, and 0.8 of that from V2.
- Life is 250 ticks (5 s), 100 at V5. It also ends outside the world or 60 units from the hero.

### 3.5 Damage
- **V1:** a line query from the last to the new position posts a hit of `row.damage` (+0x6C). Every moby
  within 4 units then takes splash (+0x70), pushed 4 out and 6 up. The code passes the missile itself as the
  one to skip, so **the enemy hit directly also takes the splash**, although the source comment says otherwise.
- **V2+:** the line hit does no damage itself. `ryno_seeker_blast` gives every enemy in the radius
  `row.damage` with no push. An enemy that would die is instead sent to a coloured fade-out death
  (`death_list_add`, kind 2).
- In that fade death the code adds the kill's XP straight to `D_00142DE0[151]`, the RY3NO's own XP.
  (The decomp's local names call this field "bolts". It is offset 0x25C, which is item 151 of `item_xp`.)

### 3.6 RYNOCIRATOR (V5)
1. A rally point is set 10 units ahead of the hero and 3 up.
2. All 16 missiles are fired with **no target**, on wide spirals (50 to 70 degrees), and gather at the point.
3. The first missile creates the "sun": 25 ticks hidden, then 53 ticks of 24 rays and a white screen flash.
4. Then up to **32** enemies within 60 units, all around, are struck at once. Each takes `row.damage`, or
   fades out (kind 4) if that would kill it.
5. Enemies flagged `state[0xE] == 3` are only ever damaged, never faded.

This is a different attack from V1 to V4, carried by the same weapon and the same missile class.

## 4. Data structures a port needs

| Structure | Contents |
|---|---|
| Per-level stats | missiles, target cap, range, cone, rate factor, speed factor, damage, splash, blast radius, life |
| Missile | position, direction, spiral angle, spin and its rate, speed, life, delay, target slot + identity, level at launch, trail points |
| Target claims | 32 entries: target, ticks left |
| Strike | rally point, phase, timer, "first missile has fired it" flag |

RAC3 missiles use 0x80 (V1) and 0xC0 (V2+) bytes of moby variables. The layouts need not be copied.

## 5. RAC2 already has a relative

RAC2's RYNO II is `UpdateLockOnWeapon` (`func_L00_003C8A90`, `L00_003C6298-charge-g8.c`), and RAC3's source
comments call it `ryno_update`'s twin. The structure matches closely: state 0x1D, the same 25/45 degree cone
and 48-unit range, the same markers, the same breakable-object check, claims and muzzle light.

| | RAC2 RYNO II | RAC3 RY3NO |
|---|---|---|
| Missiles per shot | 1 | 8 or 16 |
| Targeting | `SelectBestTargetInCone` `func_002AF580` | `gun_aim_target` |
| Claims | `KeyOwnerTableInsert` `func_L00_0037DD18`, `pair_choose_owner_for_key` `func_L00_0037DEF8` | `target_claim`, `target_next_unclaimed` |
| Rocket | class 3799, `homing_l00_shot_update_3` `func_L00_0040A4A8` | classes 0x1873, 0x1DCE |
| Homing | leads the target's motion all flight | pulls in only within 5 units |
| Damage | direct hit, RAC2 row 44 `+0x70` | direct + splash, or area only |

## 6. Uncertainties

- Row values must come from the user's own RAC3 data. Nothing here gives the damage or fire rate.
- Hero state 0x1D as "aiming stance" is inferred.
- `m+0x7C` is set to 4, 6 and 7 at V2, V3 and V4. It looks like a mask of visible gun parts. Not confirmed.
- Which held class (0x1871 or 0x1DE1) belongs to which version is in the row data, not read.
- XP for V5 strike kills: `ryno_sun_update` adds none itself. V5 is the last level, so it has no effect there.
- The rate countdown helper `func_L01_0040E050` has no C definition in the repository, so its unit
  (seconds) is an assumption.
- `include/names.h` and `config/names.tsv` do differ between the pin and the newer GitHub head (added names).
