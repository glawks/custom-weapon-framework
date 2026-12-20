# Phase 1: borrowed id safety

**Verdict.** No candidate id is confirmed safe yet, so the prototype uses none. Source analysis of
all three releases rules out seven of the twelve candidates (0, 6, 15, 34, 47, 48, 52) and finds
no code use of the other five (1, 11, 33, 35, 40) in any release. Those five are now blocked
only on level data that no checked-in file holds. The read-only probe mod in
[`probes/id-probe`](https://github.com/glawks/custom-weapon-tools/tree/main/probes/id-probe) (in glawks/custom-weapon-tools since 20 Dec 2026) collects that data on a real disc, and the
[runtime checklist](#what-runtime-testing-must-show) below says what has to pass before any of
the five may be used.

## Method

The rac2-decomp at OpenRAC's pinned commit `c1fb0816` is 100% matched C on every release:
8,527 of 8,527 functions on USA v1.01, 8,608 of 8,608 on PAL, 8,580 of 8,580 on USA v2.00
(`progress/*/report.json`). Shared code is one C source for all three. Code that differs is in
`src/pal/` and `src/us2/` (5,025 files), and the scans read those folders too. So every
instruction the game can run is searchable as C. Data is not: item records, the weapons-list
mapping table, vendor prices, crate and moby parameters are bytes on the disc.

Three scans (in [`tools/id-scan`](https://github.com/glawks/custom-weapon-tools/tree/main/tools/id-scan) of glawks/custom-weapon-tools; each takes the decomp checkout as its argument):

1. `scan_ids.py`: every symbol, readable alias, `base[N]`, `base + N` and raw address that lands
   on a candidate's element of a per-item array: record row, ammo, experience, mod bits, chunk 45,
   owned, new. It reads release-tagged symbols (`D_PAL_`, `D_US2_`) with that release's
   addresses. It also finds every call to `Item_Give`, `Item_Equip`, `Weapon_TakeAmmo`,
   `Weapon_LevelUp`, `Item_Upgrade` and `Item_Colors` with a constant id.
2. `scan_switch.py`: switches and comparisons or assignments of a candidate value on an item-like
   expression.
3. `scan_funcs.py`: every candidate literal (in `==`, `!=`, `case`, assignment or call argument)
   inside any function that touches an item array, an item function, the record table, the hand
   or the equipment tables. I reviewed the results by hand.

These three found everything listed below. A manual reading of the equipment, give, vendor, ammo
drop, weapons-list and experience code found two uses that the first two scans had missed: the
boots and helmet defaults, and `hero_is_slot_item_one_of_four`. Scan 3 was added to catch that
kind of use.

## Results by id

| Id | Verdict | Evidence (v1.01 paths; the same in PAL and v2.00 unless stated) |
|---|---|---|
| 0 | **Unsafe** | The "empty" value of the quick select, the hand (0 becomes the Lancer at level start) and the equipment slots; `gfx_run_filter_over_all_slots` and `level_validate_item_list` skip or erase it; a real save holds experience 82 on id 0, so kills credit it. |
| 1 | **No code use found**: pending runtime | No element symbol, constant index, raw address, item call, item switch or item comparison in any release. |
| 6 | **Unsafe** | A real item owned from the start: `level_grant_starting_items` sets owned[6] and new[6] directly (`src/game/00290978-rc2.c`); the weapons grid reads owned[6] and row 6's text (`grid_menu_get_selected_text_id`, `src/game/003439A0.c`, PAL `003459F8.c`, v2.00 `003448C0.c`). Owned in a real save. |
| 11 | **No code use found**: pending runtime | All hits were hero state numbers, collision materials (`weapon_get_group` takes a surface) or animation lengths. One raw address in v2.00 Endako (`0x1A7B03`) is owned[3] there (v2.00 owned starts at 0x1A7B00), not 11. |
| 15 | **Unsafe** | `ProcessHeroEquippedItemInput` (`src/levels/shared/L00_002C9448-g8.c:323`, Oozla's copy `L01_002BEB90-action-g8.c:257`) runs the glove-throw input for id 15 in hand, with 12, 17 and 31. A crate of kind 4 drops ammo for item 15 (`src/game/0030F7B0-loot-g8.c:44`). A cut weapon whose code remains: in hand it would not behave as the record we copy. |
| 33 | **No code use found**: pending runtime | No hits of any kind beyond level data that happens to sit at record-table addresses on other levels. |
| 34 | **Unsafe** | The thrown-object weapon: `g_throw_weapon_index` is row[34] (`src/game/0030F7B0-throw.c`, and the release copies); `UpdateHeldBot` reads row[0x22] 12 times (`L00_003AE900-g8.c`). |
| 35 | **No code use found**: pending runtime | Hits were hero state 0x23 and an ammo pickup's colour byte. |
| 40 | **No code use found**: pending runtime | Hits were hero state 0x28, a menu status id and a draw size. |
| 47 | **Unsafe** | The helmet: given at every level start until owned (`level_grant_starting_items`), the default of equipment slot 2 (`L00_002AFBC0-equip.c:283`, `L00_002AFBC0.c:307`), tested by `hero_is_slot_item_special`. Owned in a real save. |
| 48 | **Unsafe** | Given by Barlow's conversation NPC through `Item_Give(0x30)` on all three releases (`src/levels/04_barlow/L04_00423258-g8.c:120`, PAL `L04_00427F88-g8.c`, v2.00 `L04_00424978-sw-g8.c`). |
| 52 | **Unsafe** | The plain boots: the default of equipment slot 1 (`L00_002AFBC0-equip.c:285`), one of the four boots ids (19, 20, 52, 54) in `hero_is_slot_item_one_of_four` (`L00_002A6420.c:619`); the save editor sees 0 or 52 in the boots slot. |

So the usable candidates shrink from the design's seven (1, 11, 15, 33, 35, 40, 52) to five: **1,
11, 33, 35, 40**. If all five pass at runtime, the design's pool still has two hand proxies and up
to three display proxies.

## What source analysis cannot show

Each item below is level or disc data, and each could make a source-clean id unusable:

1. **The candidate's own record row on every level.** `+0x00` (exists), `+0x04` (version),
   `+0x0C` (equipment slot), `+0x14` (class), `+0x3C` (icon), `+0x4A/+0x4C` (links). The game's
   behaviour for an owned id follows its record: `help_store_id_in_slot_list` adds an id to the
   weapons list when `+0x00 != 0`, `+0x04 == 0` and it has a price or an ammo price; the vendor's
   challenge-mode pass offers every id whose record is active. A leftover record could put a
   ghost weapon in menus.
2. **Links into a candidate's row.** If any upgrade chain's `+0x4A/+0x4C` leads to row 1, 11, 33,
   35 or 40, that row is another item's version, not a spare.
3. **The weapons-list mapping table** (`D_002403C0`, level data). An id listed there is added to
   the weapons list at every level start by `gfx_run_filter_over_all_slots`.
4. **Level objects that name an item id in their data.** Pickups, NPCs, crates and vendors that
   pass an id from their parameters to `Item_Give`/`Item_Equip`, ammo pickups (`SpawnWeaponAmmoPickup`)
   and experience credit (`SetDeathBits` reads the id from a moby's data at +0x17, or a 56-entry
   weight table).
5. **Vendor price rows** (`g_vendor_price_table[id]`), read for ammo of any owned id.

## What runtime testing must show

The probe (read-only: it writes no game memory, and its hooks call the originals unchanged) logs
these on each release. A candidate passes stage 1 when, on **each** of PAL, NTSC-U v1.01 and
NTSC-U v2.00:

- [ ] Its record row on every level visited is empty or inert: `exists == 0`, or no price, no
      ammo price, no class and no icon. Log lines: `[probe] level N item ID row ...` and the hex rows.
- [ ] No row links into it: `[probe] level N links into candidate rows: none`.
- [ ] It is not in the mapping table: `[probe] level N mapping table candidates: none` (and the
      table ends with `-2`, which shows the address is right on that release).
- [ ] Nothing in play calls `Item_Give`, `Item_Equip`, `Weapon_TakeAmmo`, `Weapon_LevelUp` or
      `Item_Upgrade` with it, and none of its bytes changes, and it never appears in the hand,
      the equipment slots, the quick select or the weapons list. Log lines: none beyond the
      per-level dumps.

Coverage needed: a new game through at least Oozla, Endako and Barlow (Barlow gives id 48: the
probe must log `Item_Give(48)`, which shows the hooks work on that release); one vendor visit; one
death; one save and load; one ship flight to another planet. All 27 levels are needed for a full
record dump. A cheat or save that unlocks every planet makes that quick.

Only after that comes the **equip test** (the design's stage 1 second half), which writes memory
and is not in the probe: copy a stock weapon's record into one passing id, set owned, call
`Item_Equip`, fire, switch away, save, load, die and change level, checking the hand, HUD icon,
ammo and the save. It needs the user's go-ahead because it changes game state.

## How to run the probe

```sh
python3 tools/fetch_sdk.py
cmake -S . -B build -G Ninja && cmake --build build
python3 .sdk/openrac-mod-sdk-1.42.4/tools/package_mod.py build/package/orw_id_probe -o dist
```

Install `dist/openrac-weapons-id-probe-0.1.0-<platform>.zip` in the launcher's Mods tab (or
build it on the machine that runs OpenRAC), play as above, then collect the `[probe]` lines from
the session log. The "Log every item" setting adds every id's gives, equips and hand changes, as
a check that the hooks see normal play.
