# RY3NO compatibility assessment

Compares `RY3NO_BACKPORT_ANALYSIS.md` with `WEAPON_FRAMEWORK_ARCHITECTURE.md`. Nothing here has been built
or tried in a game, so every class is a judgement from source.

**Classes:** 1 directly reusable. 2 adaptable. 3 framework extension. 4 new engine functionality (new code
against RAC2 or the SDK that neither the framework nor the SDK provides). 5 recreation required (RAC3 content
or behaviour rebuilt for RAC2).

## 1. Summary

| Part | Class | How |
|---|---|---|
| Registration, ownership, save | 1 | service `register_weapon` |
| Ammo caps 25/30/35/40/50 | 1 | `level_max_ammo` |
| Five levels, XP, refill on level-up | 1 | `level_xp`; thresholds from RAC3 data, scaled to RAC2 |
| One ammo per volley, hold to fire | 1 | `orw_trigger`, one `shoot` per volley |
| Fire rate change at V2 | 2 | the mod gates its own rate; framework cooldown set to the shorter one |
| Kill credit after a weapon switch | 1 | `post_hit_ex` |
| Vendor, crate ammo, HUD, quick select | 1 | descriptor fields |
| Icon and Weapons picture | 2 | `set_icon_pixels`, `menu_picture`; needs RAC3 art read or new art |
| Name change to RYNOCIRATOR | 3 | optional per-level name |
| Gun model from RAC3 | 3 | `rac3` in `reads_games`; per-level model or parts for V2 to V5 |
| Hand pose | 2 | Lancer or Gravity Bomb look. RYNO II (44) look would be class 3 |
| Target acquisition | 2 | RAC2 `SelectBestTargetInCone`, or a small version in the mod |
| Target claims | 5 | 32-entry table in the mod, plain logic |
| Missile movement and homing | 5 | simulated in the mod |
| Missile collision | 2 | RAC2 `CollLine` by address, as in blaster-example, extended to 3 discs |
| Direct damage | 1 | `post_hit_ex` |
| Splash damage | 5 | sphere test in the mod, then `post_hit_ex` per victim |
| Knockback | 4 | RAC2's hit takes a direction; push strength is not known to be controllable |
| Fade-out death (V2+) | 4 | no RAC2 equivalent identified |
| Explosion, trail, smoke | 5 | props with additive blend, following blaster-example |
| Lock-on markers | 2 | overlay image, as blaster-example does |
| Muzzle light | 4 | no SDK call for dynamic lights found; glow prop as substitute |
| Screen warp | 2 | SDK `haze_set` makes a similar wobble; RAC2 support to be tested |
| RYNOCIRATOR gather and strike | 5 | mod logic on top of the same missiles |
| Rays and white flash | 5 | props and overlay |
| Sounds | 2 | `sound_load`, `sound_play`, or `moby_sound_play` for a RAC2 moby's own sounds; RAC3 sounds need a rights-safe route |

## 2. Areas of special attention

### Projectile movement and homing
RAC3 and RAC2 home differently (analysis, sections 3.4 and 5). Two ways exist:

| | A. Missiles simulated by the mod | B. RAC2's own RYNO II rockets (`moby_spawn_live`, class 3799) |
|---|---|---|
| Path | RAC3's corkscrew and 5-unit pull | RAC2's leading homing, no corkscrew |
| V5 spiral and rally point | yes | no: a rocket needs a target to turn |
| Damage | ours, per level | RAC2 row 44's, shared with the real RYNO II |
| XP | `post_hit_ex` credit | likely goes to item 44, which `kWatchedXp` ignores |
| Splash | ours | none seen in the rocket's update |
| Visuals | we draw them | free |
| Limits | 256 props shared by all mods | 128 shots a tick, 32 moby slots kept free |
| Unknown | cost of up to 16 missiles a volley | whether class 3799 is loaded on every level |

**Recommendation: A.** It is the only one that can do V5, and it keeps damage and XP under the weapon's
control. B is a useful fallback and a quick visual comparison.

### Target acquisition and tracking
RAC2's `SelectBestTargetInCone` takes the same kind of arguments (origin, direction, cone, range, output list)
and is used by its RYNO II with the same 25/45 degree cone and 48 range. Calling it needs a verified address
and calling convention on each disc, and it is reported in the SDK docs that RAC2 target picks can depend on
what was drawn last frame, which would hurt V5's all-round strike. A mod-side version over `moby_list` avoids
both and can be host-tested. **Recommended: mod-side selection, `CollLine` only for sight checks.** A target must be
stored with an identity check, because moby slots are reused.

### Several targets
No gap. RAC3's rule (first unclaimed, else the claim ending soonest) is self-contained.

### Collision and damage
- `collision_line` is not available on RAC2. `CollLine` (`func_002761F8`) is, and blaster-example calls it on
  NTSC-U v1.01. PAL and NTSC-U v2.00 addresses must be found and checked.
- Up to 16 missiles need up to 16 line queries a tick, more with overlapping volleys. Cost is unmeasured.
- `post_hit` uses the normal hit kind (0x10001). Whether crates and breakables react to it like a native
  rocket must be tested.
- Damage numbers do not carry over: RAC2 enemies have different health. Values need tuning in game.

### Explosions and effects
RAC3's `explosion_spawn` and particle calls have no confirmed SDK route on RAC2. RAC2 has relatives
(`parented_explosion_spawn`, `func_L00_00414020`), but calling them by address is unproven. Start with props.

### RYNOCIRATOR
Feasible as **level 5 of the same registered weapon**, as in RAC3. Its attack is new logic, but it needs
nothing from the engine that V1 to V4 do not need, except the full-screen flash (overlay) and rays (props).
Kills by the strike are ordinary `post_hit_ex` hits at first. The fade-out death is optional polish.

## 3. Framework changes that RY3NO justifies

| # | Change | Why | Benefits others |
|---|---|---|---|
| F1 | Accept older `orw_weapon_desc` sizes in `svc_register` | any new field breaks built mods (L3) | yes, all mods |
| F2 | Add `rac3` to `reads_games` | gun model and icon from the user's own RAC3 data | yes, all RAC3 ports |
| F3 | Optional per-level name | RYNOCIRATOR | yes, any weapon renamed on upgrade |
| F4 | Optional per-level model | V5 gun, if its model differs | yes; decide after seeing the models |

**Not justified yet:** a framework projectile, homing, area damage or effects system. RY3NO is its first user,
so that code belongs in the weapon, in separate files with no RY3NO names where that is natural. If a second
weapon needs it, move it then. RYNO II as a look, and item 44 in `kWatchedXp`, are only needed for option B or
if the Lancer pose looks wrong.
