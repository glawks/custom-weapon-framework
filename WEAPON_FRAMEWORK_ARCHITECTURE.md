# Weapon framework architecture

An audit of the Custom Weapon Framework as it is, made to judge how a RAC3 weapon can be added to it.
Nothing in the framework was changed for this audit.

- Audited: v0.58.0, commit `71d939c126fbfd9467f6188f97e8d5ae287d2f3a` (base of `rac3-backport`)
- SDK: OpenRAC mod SDK 1.42.4 (`sdk.lock`), API 1.42
- Baseline: built on Linux from a separate copy; both host tests (`orw_registry`, `orw_proxy_backend`) pass.
  The mod was **not** run in a game. In-game statements come from the repository's own docs.

Labels: **[F]** confirmed in source, **[D]** stated by the repo's docs and not re-tested, **[A]** assumption.

## 1. Shape

```
weapon mod (own package, own fire logic)
   |  service "custom-weapon-framework/registry"  include/openrac-weapons/service.h
src/mod/main.cpp        SDK hooks, service functions, HUD, wheel, settings, save
   |-- src/core/        Registry: definitions, ammo, XP, levels, save. No game or SDK code
   |-- src/backend/rac2 ProxyBackend: shows any custom weapon through one borrowed item
   |-- src/mod/*.hpp    vendor, Weapons page, icons, pictures, crate ammo
```

| File | Role |
|---|---|
| `src/core/weapon.hpp` | `WeaponDef`, `WeaponState`, `WeaponFlags`, `Result`, `kMaxLevels` (8) |
| `src/core/registry.hpp/.cpp` | `orw::Registry` |
| `src/core/backend.hpp` | backend interface (`ready`, `request_hand`, `in_hand`, `tick`, save hooks) |
| `src/backend/rac2/proxy_backend.hpp/.cpp` | `ProxyBackend`: equip, row 33, kill credit, model, quick select |
| `src/backend/rac2/engine.hpp`, `sdk_engine.hpp` | the `Engine` interface and its SDK implementation (tests use a fake) |
| `src/backend/rac2/discs.hpp` | every per-disc address and the `kUi*` feature groups |
| `src/mod/main.cpp` | `load`, `on_tick`, `on_pad`, `run_triggers`, all `svc_*` functions |
| `src/mod/vendor_native.hpp` | native vendor entries, prices, preview |
| `src/mod/menu_pages.hpp` | Weapons screen and Quick Select editor, page 2 |
| `src/mod/icon_store.hpp`, `weapon_picture.hpp` | icons and Weapons screen pictures |
| `src/mod/ammo_drops.hpp` | crate ammo |
| `include/openrac-weapons/service.h` | the public C interface for weapon mods (MIT header) |
| `tests/*.cpp` | host tests for the core and the backend, no game needed |

## 2. Registration and lifecycle

1. The framework publishes its service at load. A weapon mod finds it with the SDK's `service_find` and calls
   `register_weapon` with an `orw_weapon_desc` (`svc_register`, `main.cpp:796`). **[F]**
2. `Registry::validate` checks the definition. The id is `<mod id>/<name>` and is the lasting key. The
   numeric `Handle` is per session. **[F]**
3. Registration closes before play (`Registry::close`). **[F]**
4. `grant` / `equip` / `grant_and_equip` give it and put it in hand.
5. `Registry::save` / `load` write the framework's own "ORWS" block. A weapon whose mod is missing is kept
   dormant. The level is recomputed from XP on load. **[F]**

**One borrowed item.** Every custom weapon is shown through RAC2 item id 33 (`kProxyId`).
`ProxyBackend::prepare_row` copies the row of the weapon's *look* over row 33, and switching between two
custom weapons goes through the wrench. Only one custom weapon can be in hand. Ammo, XP, level and cooldown
are separate per weapon in the registry. **[F]**

**Looks are limited to the Lancer (30) and the Gravity Bomb (42)**
(`ProxyBackend::valid_presentation`, `proxy_backend.cpp:20`). Any other look is refused at registration. **[F]**

## 3. Firing and input

- `on_pad` (`main.cpp:1629`) masks the fire button while a custom weapon is in hand and in play, so the
  look's own weapon does not fire when `ORW_FIRE_CUSTOM` is set. **[F]**
- `run_triggers` (`main.cpp:1079`) calls the mod's `orw_trigger_fn` once per tick while the weapon is in hand,
  with `held`, `pressed`, `ammo`, `level`, `ready` and `tick_seconds` (1/60 NTSC, 1/50 PAL). **[F]**
- The mod decides when to fire, calls `shoot` (`ProxyBackend::custom_shot`: takes ammo, starts the cooldown)
  and makes its own shots. **[F]**
- `ammo_per_shot` exists in `WeaponDef`, but the service never sets it, so `shoot` takes 1 round. **[F]**
- `cooldown_seconds` is one value for all levels. A mod can gate its own rate instead. **[F]**
- There is no secondary fire, charge support or hero fire-animation call. **[F]**

## 4. Ammo, XP and levels

- Up to 8 levels: `level_xp` (rising thresholds) and `level_max_ammo` (cap at each). A level-up fills the
  ammo to the new cap. `xp_scale` multiplies a kill's XP. **[F]**
- `WeaponDef::level_presentation` (a look per level) exists in the core but not in `orw_weapon_desc`. **[F]**
- Name, damage and cooldown have no per-level fields. Damage belongs to the mod: it passes a number with
  each hit. **[F]**
- No callback announces a level-up through the service. The level is in `orw_trigger.level` and `info`. **[F]**
- Kill credit: `post_hit` / `post_hit_ex` call `ProxyBackend::note_hit`, which credits the victim's death to
  that weapon for 600 ticks, even after a switch. Without a note, `before_record_death` /
  `after_record_death` watch the XP of items 33, 30 and 42 only (`kWatchedXp`). XP that the game gives to
  another item is **not** moved to the custom weapon unless there is a hit note. **[F]**

## 5. Projectiles, damage, homing, effects

The framework has **no** projectile, targeting, homing, area damage, explosion, particle or sound system. **[F]**
A weapon mod does these with the SDK, and the framework only posts its hits (`post_hit`, `post_hit_ex`).

What the SDK offers a RAC2 mod for this:

| Need | SDK call | On RAC2 |
|---|---|---|
| Enumerate creatures | `moby_list`, `moby_list2` | yes |
| Collision mesh | `collision_triangles` | yes (`port/game/rac2/host/collision_triangles.c`) |
| Game's line query | `collision_line` | no. `docs/MODS.md` gives it to rac1 only |
| Call a game function | `function(name)`, `function_at(address)` | yes, by per-disc address |
| Spawn a real shot | `moby_spawn_live` | yes, 9 classes, incl. the RYNO II rocket (3799) |
| Draw meshes | `prop_create`, `prop_pose` | yes, 256 props for all mods together |
| Native particles | `particle_spawn_ex` | "part" in `docs/effects.md`; the repo's guide says mods do not get it |
| Camera shake | `camera_shake` | no |
| Screen overlay | `on_overlay`, `on_overlay_phases` | yes, with additive blend |
| Sounds | `sound_load`, `sound_play` | yes, 64 sounds a mod, 16 voices for all mods |

`glawks/blaster-example` (`91ebc21`) is the working pattern: `gc_world.h` calls RAC2's `CollLine`
(`func_002761F8`) through `api->function`, `blaster_target.h` does a cone and sight check,
`blaster_play.h` moves its shots, and `gc_damage.h` posts hits and tracks kills. It is NTSC-U only.

## 6. Vendor, HUD, menus, visuals, audio

- **Vendor:** `price`, `ammo_price` and `vendor_planet` give native entries, purchase and preview
  (`vendor_native.hpp`). **[F]**
- **HUD and quick select:** native weapon box, wheel names, icons, level colours, XP bars, EQS support. **[F]**
- **Weapons screen:** page 2, with a PNG picture per weapon (`menu_picture`). **[F]**
- **Icon:** `icon_picture` or `set_icon_pixels`. **[F]**
- **Model:** `model_game` + `model_source` name a `.glb` in another installed game's prepared data.
  `prepare_model` (`main.cpp:238`) copies it at run time, so no game asset ships with a mod. The framework's
  manifest lists `reads_games: ["rac1", "rac2"]`, so **RAC3 data cannot be read today**. **[F]**
- **Per-level model:** none. One model per weapon. **[F]**
- **Audio:** none in the framework. **[F]**

## 7. Platform compatibility

- Discs: NTSC-U v1.01, PAL and NTSC-U v2.00, with addresses in `discs.hpp` and all `kUi*` groups on. **[F]**
  The docs report Windows testing on all three. **[D]**
- Solo only. SDK API 1.42 is required. **[F]**
- PAL runs at 50 Hz and NTSC-U at 60 Hz. Weapon code must use `tick_seconds`. **[F]**

## 8. Extension points

1. The service: a new weapon mod needs no framework change if section 9 does not block it.
2. New fields at the **end** of `orw_weapon_desc`, and functions at the end of `orw_service_v1`.
3. `valid_presentation`, to allow another look (its held class loads on equip, per `docs/05`; needs testing).
4. `Engine` and `discs.hpp`, for new per-disc addresses.
5. `kWatchedXp`, if native shots of another item should earn XP.

## 9. Limitations that matter to a backport

| # | Limitation | Where |
|---|---|---|
| L1 | One name for all levels, so "RYNOCIRATOR" cannot replace "RY3NO" at V5 | `WeaponDef::name` |
| L2 | RAC3 data is not readable | `openrac-mod.json` `reads_games` |
| L3 | Growing `orw_weapon_desc` breaks mods already built: `svc_register` refuses `size < sizeof(orw_weapon_desc)`, although the header promises older sizes work | `main.cpp:797` |
| L4 | Only two looks (hand pose) | `valid_presentation` |
| L5 | One model per weapon | `WeaponDef::model` |
| L6 | No projectile, targeting or area helpers | by design |
| L7 | XP from native shots of other items is not collected | `kWatchedXp` |

L3 is an existing defect. It should be fixed before any field is added.

## 10. Reusable for a backport

Unchanged: registration, ids, ownership, ammo, five levels, XP, saves, kill credit, fire input, vendor, crate
ammo, HUD, quick select, Weapons screen, icons, pictures, disc handling. Everything that makes the weapon
*behave* (missiles, targeting, damage shape, effects, sound) is the weapon mod's own work.
