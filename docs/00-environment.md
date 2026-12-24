# Phase 0: SDK, engine and environment

What the prototype builds on, read on 2026-12-16 from the sources below. Nothing here was run on a
disc; claims are from source unless marked otherwise.

| Source | Revision | Used for |
|---|---|---|
| OpenRAC/OpenRAC `sdk/`, `port/game/rac2*` | `74ba0b196` (master) | SDK API, RaC2 hook points, the port's own RaC2 weapon code, per-release address maps |
| OpenRAC mod SDK release | `1.42.6` (`sdk.lock`, pinned by its commit; needs git) | the SDK this repo builds against, the same one openrac-mods pins |
| OpenRAC/rac2-decomp | `c1fb0816` (the commit OpenRAC pins in `games/rac2/game.json`) | game code of all three releases |
| OpenRAC/openrac-mods | master | native mod conventions for RaC2 (ammo-max, difficulty-mod) |
| Earlier docs | [investigation](https://claude.ai/artifact/DT9LacFa59NjDvuSuYV9w6), [framework design](https://claude.ai/artifact/6kEWn6okuadwBVnJmnSR1z) | starting point, re-verified below |

## Project structure and build

The SDK's own layout, as in `sdk/template` and openrac-mods: one top-level `CMakeLists.txt` that
finds the SDK (`find_package(OpenRACMod 1.42)`) and adds one folder per mod, each with an
`openrac-mod.json` manifest and an `openrac_add_mod()` target. `tools/fetch_sdk.py` (copied from
the SDK template) downloads the SDK that `sdk.lock` pins into `.sdk/`.

```sh
python3 tools/fetch_sdk.py
cmake -S . -B build -G Ninja
cmake --build build
python3 .sdk/openrac-mod-sdk-1.42.4/tools/package_mod.py build/package/<mod> -o dist
```

Built and packaged on Linux x86_64 with GCC on 2026-12-16 with no warnings (`-Wall -Wextra`).

Manifest conventions for a mod that runs on all three discs: `"games": {"rac2": ["ntsc", "pal",
"ntsc2"]}`, hooks named by id (`rac2.item.equip`), `"api": "1.42"` (services need 1.42).
`openrac_api.version` is `"ntsc"` (USA v1.01), `"pal"` (Europe v1.00) or `"ntsc2"` (USA v2.00).

## SDK APIs the prototype will use (all exist in 1.42.4)

| Need | API | Notes |
|---|---|---|
| Game memory | `api->memory` / `Mod::memory()` | game address `a` is `memory + a` |
| Level data addresses | `relocate_data`, `relocate_level_data`, `loaded_level` | the record table and the weapons-list table move per level |
| Hooks | `hook` / `Mod::hook<rac2::X>` | only during load; last loaded runs first |
| Per tick | `on_frame` | after each game tick |
| Item record of an id | `weapon_record(item)` | `WEAPON_TABLE + g_item_slot_to_record[item] * 0xE0`, any id 0..55, 0 outside a level (`port/game/rac2/host/weapon_shots.c:1510`) |
| Shots | `on_weapon_fire`, `on_shot_end`, `weapon_refire`, `moby_spawn_live` | RaC2's live shot classes 1498, 3799, 3329, 1496, 121, 3300, 3684, 203, 4966 only |
| Shot look | `weapon_look(item, material, rgb)` | render-only, by native item id |
| Hits | `moby_hit`, `on_moby_hit` | `on_moby_hit` is one mod per game |
| Mod save data | `save_data_set`, `save_data_get`, `on_save_data` | up to 64 KB, `<save>.moddata` beside the game's save |
| Cross-mod API | `service_provide`, `service_find`, `on_mods_loaded` | the framework's public API and EQS's optional lookup |
| Input | `on_pad`, `input`, `take_input` | for the test interface |
| On-screen text | `hud_text_set`, `play_card`, `on_overlay` | for the test interface and diagnostics |

Not in the SDK for RaC2: there is no `rac2_reserve_item_ids` or `rac2_weapon_register`
(`rac1_reserve_item_ids` and `rac1_weapon_register` are RaC1 only). The prototype has to manage
borrowed ids itself, through memory and hooks.

### RaC2 hook points that matter (`sdk/include/openrac/games/rac2.h`)

| Hook | Game function (v1.01) | Role for custom weapons |
|---|---|---|
| `Item_Give` (`rac2.item.give`) | `func_00288308` GiveInventoryItem | owned + new bytes, starting ammo (+0x92 when +0x88 is non-zero), weapons-list insert (`func_002883E8`), pending notice (`func_00288208`) |
| `Item_Equip` (`rac2.item.equip`) | `func_002AD860` | request to put an id in hand (or on: slot from record +0x0C) |
| `Weapon_TakeAmmo` (`rac2.weapon.take_ammo`) | `func_L00_002D3F30` | spends ammo; item -1 = the one in hand |
| `Weapon_LevelUp` (`rac2.weapon.level_up`) | `func_00287EB0` | V1 to V2 by experience |
| `Item_Upgrade` (`rac2.item.upgrade`) | `func_002887B0` | vendor Mega upgrade |
| `Vendor_BuildList`, `Vendor_Price`, `Vendor_DrawList`, `Vendor_Preview` | `func_002F6608`, ... | vendor rows (a bound proxy would otherwise be listed for ammo) |
| `Item_Colors`, `Text_ById` | `func_00336F20`, `func_00288FB8` | menu colours, names (8 text slots from `0x7F10`) |
| `Level_Load` (`rac2.level.load`) | `func_L00_00303990` | record table rewritten every load |
| `Save_Serialize` (`rac2.save.serialize`) | | restore substituted inventory bytes before the original |
| `Hero_UpdateCollectionProgress` | | weapon totals and skill points count owned ids |
| `Hero_Update` | | the hero's whole tick |

## The engine's weapon path (v1.01 names; the same C in every release)

- **Identity.** 56 item ids (0..55) shared by weapons, gadgets, packs, boots and the helmet. Every
  per-item array is indexed by the id: record row `D_00139568` (u8, the row of the 0xE0-byte
  record table that is this item's current version; identity at boot), ammo `D_00139688` (s32),
  experience `D_00139868` (s32), mod bits `D_001A7A80` (u8, save chunk 42), an unnamed byte array
  `D_001A7AB8` (chunk 45), owned `D_001A7AF8` (u8), new `D_001A7B30` (u8). The weapons list
  `D_001A7B68` keeps 32 bytes, low 6 bits the id. Quick select `D_001A73B8` is s32[8]. The
  equipment slots `D_001A7398` are s32[7] (0 hand, 1 boots, 2 head, 3 pack). The hero record
  `D_00189E20` keeps the item in hand at +0x1248 and its held moby at +0x1220. Per-release
  addresses: [`src/backend/rac2/discs.hpp`](../src/backend/rac2/discs.hpp).
- **Records.** The record table is level-program data (row size 0xE0, 56 base rows where row ==
  id, then upgrade rows 60..118). +0x00 exists, +0x04 version, +0x0C equipment slot, +0x14 held
  moby class, +0x3C icon, +0x42 text, +0x4A/+0x4C version links, +0x50 shot speed, +0x54 shots a
  second, +0x6C experience step, +0x70 damage, +0x80 price, +0x88 ammo price, +0x8E ammo maximum,
  +0x92 starting ammo. A level load writes the table again.
- **Registration (give).** `Item_Give` as above. A few places set owned bytes directly (Endako's
  packs, Aranos's Qwark Statuette, `level_grant_starting_items` for id 6).
- **Weapons list.** `level_grant_starting_items` (`src/game/00290978-rc2.c`) runs
  `level_validate_item_list` (drops ids not in the mapping table `D_002403C0`) and
  `gfx_run_filter_over_all_slots` (adds every id the mapping table unlocks by the current planet)
  at each level start. The mapping table is level data.
- **Selection and switching.** The quick select (`src/game/0033F030-radial-g8.c`,
  `DrawWeaponSelectWheel` 0x0028D110 reads ammo by id and the record's +0x8E) and the weapons
  menu call `Item_Equip`; the hero's update carries the request out in `ApplyHeroEquipmentRequest`
  (`src/levels/shared/L00_002AFBC0-equip.c`): it uses ids 9, 0x1F and 0x2D at once instead of
  holding them, treats 10 as the wrench, and fills empty boots with 52 and an empty head with 47.
- **Firing.** Two paths. `ProcessHeroEquippedItemInput` (`L00_002C9448-g8.c`) switches on the id in
  hand for special input: 10 (wrench), 22/65 (Chopper), 46 (Tractor Beam), 13 (Swingshot), 12, 15,
  17, 31 (the glove throw), 53 (Walloper). Every other weapon fires from its held moby's update
  (the class at record +0x14, dispatched through the level's moby table), reading its record
  through `g_item_slot_to_record[id]`. Ammo is checked with `get_ammo(-1)` and spent with
  `Weapon_TakeAmmo`.
- **Ammo.** Spent per shot (`Weapon_TakeAmmo`), refilled by pickups (`UpdateWeaponAmmoPickup`),
  crate drops pick an owned weapon below its maximum (`PickAmmoDropItem`, `src/game/002A0430.c`;
  ids 0x1F, 0x3D, 0x2D, 0x4D excluded), the vendor sells ammo for every owned id with an ammo
  maximum (`shop_build_vendor_weapon_list`, `src/game/002F5220-menu.c`).
- **Experience.** `SetDeathBits` (`src/game/002A0430.c`) credits a kill's experience to the id in the
  killing moby's data (+0x17), or splits it by a 56-entry weight table.
- **Save.** The game's save copies the per-item arrays whole (chunks 9, 10, 11, 12, 13, 30, 32, 40,
  42, 45; `launcher/docs/RAC2_SAVE_FORMAT.md`). A real save (`launcher/core/tests/fixtures/rac2/
  save-oozla.bin`) has ids 6 and 47 owned and every other candidate's bytes zero, and has
  experience 82 on id 0.
- **RaC1 precedent.** `rac1_weapon_register` (`port/game/common/mod_weapon_native.inc`) runs a
  custom weapon on one reserved spare id, copies a stock weapon's records into it, and fires
  through a mod callback; it is host code in the port, not a mod.

## Corrections to the earlier documents

- `g_item_seller_flags` (0x1A7B28) is owned[48], and the Aranos seller code writes its `[1]`, which
  is owned[49] (the Qwark Statuette). The bytes are owned flags with a misleading decomp name;
  id 48 is unsafe for another reason (below).
- Ids 15 and 52, which the design kept as proxy candidates, are used by game code
  (see [01-borrowed-id-safety.md](01-borrowed-id-safety.md)).
- The weapon mod flags table the design marked "address unknown" is `D_001A7A80` (save chunk 42),
  56 bytes by id.
