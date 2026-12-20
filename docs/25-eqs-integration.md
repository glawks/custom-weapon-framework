# 25. Custom weapons on EQS wheels (release plan B)

Approved by the project owner on 19 Dec ("Yes, B1 and B2"). The framework gains three quick select
calls (B1, openrac-weapons 0.53.0). Expanded Quick Select (EQS, glawks/expanded-quick-select)
gets an optional link to them on a branch and pull request of its own (B2, EQS 2.1.0). Neither mod
requires the other.

## The problem

EQS shows wheels 2-8 by writing another page of items into the game's 8 quick select slots and
the wheel's picture cache while the wheel is open, then putting wheel 1 back. Every custom weapon
is the same game item (33), so EQS on its own:

- would add 33 to a page as if it were a stock weapon, with no idea which custom weapon it is;
- refused to show any other wheel whenever wheel 1 held a custom weapon, because the framework
  gives each 33 slot its own weapon's icon and EQS checks icons against the item table;
- could not save which custom weapon sat in which slot.

The framework kept one map, slot to weapon (`m_quick_weapon`), for the game's 8 slots. It
didn't know when EQS swapped those slots.

## B1: the framework (0.53.0)

Three calls were added at the end of `orw_service_v1` (append-only, so check `size`):

| Call | What it does |
|---|---|
| `slot_weapon(slot, &h)` | The custom weapon that slot 0-7 stands for now (0 none). |
| `set_slot_weapon(slot, h)` | The caller wrote the item into the slot (and the cache) for `h`, or `h` 0 for none. Only the map changes. With nothing bound, `h` is bound (row only) so the game draws its slot. Quiet and cheap: EQS calls it on every pad report while it shows a page. |
| `claim_quick_select(on)` | The caller places custom weapons, so see below. |

While the claim is held:

- A newly bound weapon is not put in an empty slot on wheel 1 by the framework. EQS places it on
  wheels 2-8, as it does stock weapons.
- The Quick Select editor's page 2 (`assign_quick`) writes only the editor's ring. EQS copies the
  ring into the right wheel. The game also copies the ring to the slots when the editor closes.
- Closing the wheel on the same slot number as last time counts as a pick, because it may be
  another wheel's slot.

These apply with or without a claim:

- The slot the wheel closed on is read from the map as it was at the previous tick
  (`m_prev_quick`), because EQS puts wheel 1 back as the wheel closes, possibly before the
  framework's tick.
- The save data's quick select trailer is written when its ids change, not only when the
  revision does, because `set_slot_weapon` doesn't bump the revision.

Unit test: `test_quick_select_claimed_by_a_paged_wheel` (tests/proxy_backend_test.cpp).

## B2: EQS (2.1.0, branch `claude/framework-weapons`)

- Finds `openrac-weapons/registry` in `on_mods_loaded`. It uses it for pages only if the table has
  the 0.53.0 calls. It claims quick select when 2 or more wheels are set.
- Item 33 (the catalog's `item`) is never filled in as a stock weapon. Owned, usable custom
  weapons fill empty slots of wheels 2-8 that the player hasn't customised, in registration
  order, once each (a weapon already on wheel 1 or any page is skipped).
- When it shows a page (wheel or editor), it writes 33 with the weapon's catalog icon, then
  calls `set_slot_weapon` for all 8 slots. It reads wheel 1's map first with `slot_weapon` and
  sets it back when it restores wheel 1.
- The icon check accepts any icon on a 33 slot. When it restores the cache, a 33 slot is matched
  by item only, because the framework may write its icon again.
- Saving: the wheel's item file keeps 0 in a custom slot. The weapon's id goes in
  `weapons/save-slot-N-page-M.txt` beside it. Without the framework those slots are empty, and EQS
  never writes 33 into the game.

## Risks to test

1. The editor across wheels with custom weapons is the most involved part: page switches, Square
   to clear, picking a custom weapon on the framework's editor page 2 while EQS shows wheel 2+,
   and leaving the editor from wheel 2+.
2. Picking a custom weapon from wheel 2+ while a stock weapon is in hand, and while another custom
   weapon is in hand (the switch goes through the wrench).
3. If the stamp moves when the wheel is cancelled without a pick, the "same slot again" rule
   could switch weapons. Watch for an unexpected switch after opening and closing the wheel.
4. Icons: a weapon only on wheel 2+ ranks below wheel 1's weapons for the icon slots (24 by
   default), so it could show its look's icon on a very full level.
5. EQS's editor gives up ("editor cache not initialised/matched") if the ring and slots disagree
   on entry. Under a claim the framework's editor page 2 no longer writes the slots itself, but
   the game copies the ring to the slots on exit anyway.

## B3: test steps

Use a backed-up save. Settings: EQS "Weapon wheels" 2 or 3, framework `quick_select` on. Turn on
EQS `debug_logging` for the logs.

1. **Both mods, NTSC-U v1.01.** The log has "RAC2: openrac-weapons found: custom weapons can go
   on the extra wheels" (EQS) and "quick select claimed by another mod" (framework).
2. Own two custom weapons, for example the test weapons through OpenRAC's menu. Within a second
   or two each one appears on wheel 2 (L1/R1 in the wheel). Wheel 1 is unchanged.
3. Hold a stock weapon. Open the wheel, go to wheel 2 and pick a custom weapon. It comes into
   hand with its own model, name and ammo on the wheel.
4. With it in hand, pick the other custom weapon on wheel 2. It switches (through the wrench).
5. Pick the same slot number on wheel 1 (a stock weapon), then on wheel 2 again. Each pick gives
   the right weapon.
6. Open and close the wheel without moving. Nothing changes in hand.
7. Pause, then go to Quick Select: L2/R2 to wheel 2. The custom weapons are on the ring with their
   icons. Square clears one. Put a custom weapon back with the framework's page 2 (R2 in the
   Weapons grid of the editor). Leave the editor from wheel 2. Wheel 1 is as it was and wheel 2
   is as edited.
8. Save, quit to the menu, load. Then restart the game and load again. Wheel 2's custom weapons
   are still there, and so are wheel 1's.
9. **EQS off, framework on:** wheel 1 works as before 0.53.0, and a new weapon goes in an empty
   wheel 1 slot.
10. **Framework off, EQS on:** wheel 2's custom slots are empty and nothing crashes. Turn the
    framework back on: they come back (if nothing else took the slot).
11. Repeat 2-8 on PAL and v2.00.

## B3 result (20 Dec)

The project owner tested EQS 2.1.0 with framework 0.54.2 on NTSC-U, PAL and v2.00: PASS. EQS PR #5 approved for merge.
