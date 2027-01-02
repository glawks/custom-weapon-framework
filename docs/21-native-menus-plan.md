# 21. Plan: custom weapons drawn natively in the Weapons screen, editor and wheel

Based on docs/20 (all four menus call `Item_Colors` once per cell or slot, and each can be told
apart). Proposed 18 Dec 2026; build only after approval. NTSC-U v1.01 only, like the rest of the
menu work.

## What changes

One `Item_Colors` hook (replacing the probe) that runs the game's own colours first and then,
only when the call is for item 33, finds which custom weapon the cell or slot holds and fixes
the values the game is about to draw:

| Menu | How the weapon is found | What the hook sets |
|---|---|---|
| Weapons grid (func_003478F0) | screen = Weapons; cell from the icon widget's place (inv+0x378) relative to the panel; page-2 cell list | icon widget value (inv+0x378), XP bar (meter inv+0x1C8: max +0x40, value via the game's `meter_set_value` func_00336B98), tint and bar colours (the hook's out-values, from the weapon's look version), ammo[33] for the empty-ammo backdrop check |
| Editor grid (func_00337210) | screen = editor, bars all shown; cell from the sprite's place (ed+0x7D0) | same, on ed+0x7D0 / meter ed+0x260 |
| Editor ring (func_0033FB98) | the one bar hidden (resident+0x36F28+i*0x48); slot i -> the framework's quick-select slot weapon | colours; row 33 +0x6C (XP max) and xp[33] for that slot (read after the hook) |
| In-game wheel (func_0034CEA0) | same; the trailing call (no bar hidden) is the selected item | same; the trailing call puts row 33 and xp[33] back |

Page 2 cells are written as 33 (not 0) on both screens; in the editor row 33 is marked existing
while page 2 shows (as probe 3 did). The name and "Ammo x/y" under the cursor come from the
existing `Text_ById` hook plus ammo[33]/row 33 max ammo set for the cursor's weapon, so the game
prints them. Every value written to row 33, ammo[33] or xp[33] is put back before the next game
tick that could read it for the bound weapon (end of the menu frame, or the trailing wheel call).

The overlay code for icons, XP bars, names and ammo text on these pages is then turned off
(kept behind a setting until the native path has passed).

## Steps (each tested before the next)

1. Weapons grid: icon, tint, XP bar per cell. (Overlay icons off on page 2.)
2. Weapons screen name and ammo text for the cursor cell.
3. Editor grid: the same as 1, with row 33 existing while page 2 shows.
4. Ring and wheel: per-slot colour and XP bar; wheel name (already via Text_ById).

## Risks

- **Equipped highlight on the Weapons grid**: the game compares the held item with 33 after the
  hook, so every custom cell lights up while a custom weapon is held. Keep the overlay's own
  highlight for this one detail (or a later hook point on func_0026F7A0). Not fixable natively
  with the current SDK.
- **Restoring row 33 / ammo / XP**: values swapped for one cell must not leak into play or a
  save. The framework already pauses ammo sync for the vendor; the same guard is reused, and
  writes happen only while a pause screen or the wheel draws.
- **Row 33 existing in the editor**: probe 3 showed no side effect, but a save made while it is
  set would store it; the editor has no save option, and leaving restores it.
- **Cross on a 33 cell**: still kept from the game by the page code (unchanged).
- PAL and v2.00 need their own addresses later.

## Step 1 built: 0.35.0 (setting `native_pages`, on)

Weapons screen page 2 cells hold 33; the `Item_Colors` hook (`menu_pages.hpp` `native_colors`)
finds the cell from the icon widget's place (panel + measured base + 53.5 col, 47 row, within
0.05 of a cell) and sets that cell's icon (widget value), colours (the game's own Item_Colors run
again with row 33's version byte set to the weapon's look version), XP bar (meter max +0x40 =
the level's span, value through `meter_set_value` func_00336B98), row 33 +0x6C = span (0 at the
top level, so the game fills the bar as for a maxed weapon) and ammo[33] = the weapon's ammo
(empty-ammo backdrop). The first call pauses the ammo sync and saves row 33 +0x6C and ammo[33];
leaving page 2 (L2 or the screen) puts them back. The overlay still draws the outline of the
weapon in hand, the name and the ammo text; it no longer draws page 2's icons and XP bars there.
The editor is unchanged (overlay).

Test (NTSC-U): two or more custom weapons owned, at different levels if possible.
1. Weapons screen, R2: each custom cell should show its own icon, its own XP bar and its icon in
   its level's colour, drawn by the game (no doubled icons).
2. Hold a custom weapon, reopen page 2: does the game's own highlight mark every custom cell, or
   only the right one? (Expected: every one; the overlay outline marks the right one.)
3. The game's own name/ammo text for the cursor will show the **bound** weapon's under ours:
   expected until step 2.
4. L2 and leave the menu: play on, check the held weapon's ammo in the HUD is right.
Log: `weapons page 2: ... (drawn by the game)`, `meter_set_value found`, `row 33 and its ammo put back`.

### Step 1 result (0.35.1, 18 Dec)

- PASS: page-2 Weapons cells are drawn by the game with each weapon's own icon and XP bar; row 33 and ammo[33] are put back on leaving page 2.
- Open 1: the game's equipped highlight (stub_empty_19() == cell id, checked after Item_Colors) lights every custom cell, because they all use id 33. The overlay outline is drawn on top as well.
- Open 2: name/ammo text is still overlay text drawn over the game's own (the game shows row 33's look name and ammo). Step 2 replaces this natively.
- Quick Select editor (still overlay) looks right to the user.

## Step 2 + highlight built: 0.36.0

Correction to docs/20 step 10: the grid lights a cell (colour 0x80FFDE8D on the cell frame, menu+0x98)
when `stub_empty_19() == id`. In 0.35.1 every custom cell lit while a custom weapon was in hand, so the
compare behaves as "item in hand" at runtime (the decomp body of func_0026F7A0 returns 0; not
investigated further). The cursor frame is a separate widget (menu+0xE4, pulsing), placed by
UpdateItemGridMenu.

- **Highlight**: inside Item_Colors, a custom cell that is not the active weapon (picked on page 2,
  else in hand) gets a stand-in id for the rest of its draw: an unowned item (not 33) with no "new"
  flags whose empty-ammo test (ammo[x] == 0 && row +0x88 != 0) matches the custom weapon's. Its id
  is written back at the next Item_Colors call, each tick and on leaving page 2. Only the active cell
  keeps 33, so only it lights. With no custom weapon in hand the game lights none, and the overlay
  outline is drawn as before.
- **Name**: Text_ById returns the cursor weapon's name (port text slot 0x7F12) for row 33's name id
  while native page 2 shows on the Weapons screen.
- **Ammo**: each tick, ammo[33], row 33 +0x88 (uses ammo, 0 for a weapon without ammo) and +0x8E
  (max ammo) are the cursor weapon's, so the game writes "Ammo: a/b" itself. Each cell's draw sets
  +0x88 for its own red backdrop. +0x88/+0x8C are put back on leaving page 2.
- The overlay no longer draws the name or ammo text on native page 2.

Test: Weapons screen, R2 to page 2, with a custom weapon in hand. Only that weapon's cell has the
bright frame; moving the cursor shows each weapon's own name and "Ammo: a/b" in the game's text,
with nothing drawn over it. Leave page 2 (L2 and Exit) and check page 1 names/ammo and play are normal.
The log line "unlit cells drawn with stand-in id N" says which id was borrowed.

### 0.36.0 run (18 Dec) and 0.36.1

- 0.36.0: only the active cell lit (PASS). But the other custom cells' XP bars showed full: the draw
  fills the meter when the cell's row has no XP max (+0x6C <= 0), and the stand-in (id 1) had none.
- 0.36.1: the stand-in must have an XP max and use ammo, and be unowned with ammo 0; while a custom
  cell with ammo is drawn its ammo is set to 1 (no red backdrop) and put back at the next call/tick.
  A custom weapon at its top level gets the full bar set by the hook.
- 0.36.0 run 2 (user, 18 Dec): native name and "Ammo: a/b" PASS (Test Rifle 120/120, Blaster
  172/200, no doubled text). Still open: the preview model in the top right is row 33's (the bound
  look's) for every custom cell, not each weapon's.

## 0.37.0 (18 Dec): service v1 laid out afresh, vendor planet

User (18 Dec): no mods are public yet, so v1 is cleaned rather than kept append-only. `orw_weapon_desc`
is grouped (who, behaviour, ammo, levels, vendor, hand model, menu model), `reserved0` and the
"since" markers are gone, and registration needs the full struct. The service table is grouped
(register, catalog, own/hold, fire, model/icon). New `vendor_planet` (RaC2 level id): the vendor lists
the weapon only once the game's visited flag for that level (0x1A7BC8, NTSC v1.01) is set; 0 from
the start. blaster-example 0.4.0 is rebuilt against it. Docs: MODDING-GUIDE sections 6, 7 and
stability.

## 0.44.0: same icon look on every screen (steps 3 and 4, colours)

Why the icons differed (user's screenshots, 19 Dec): all four drawers tint a cell's or slot's icon
with `shop_choose_item_colors`' colour, `g_item_level_colors[row +0x04]` (the row's version
byte). The Weapons page passed each weapon's look version (a top-level Test Lobber uses the
Gravity Bomb's last row, so it took that version's colour); the wheel had row 33's version zeroed
(0.20.0), so every custom slot had the base colour; and the editor's page 2 was drawn by the
overlay (own size, no tint, its own blending of see-through edges, hence a purple Blaster).

- Ring and wheel: the `Item_Colors` hook runs the game's own colours again for a custom slot
  (found by its one hidden XP bar) with row 33's version byte set to that slot's weapon's look
  version, as page 2 of the Weapons screen does per cell. The 0.20.0 zeroing is removed.
- Quick Select editor page 2: cells hold 33 and row 33 is marked existing while it shows (as
  probe 3), so `DrawItemGrid` draws them; the hook finds the cell from the sprite (ed +0x7D0) at
  panel + (-209, -130) + (53.5 col, 47 row) and sets its icon, colour and XP bar (meter
  ed +0x260). Calls with a hidden bar are the ring's and are skipped there. The name under the
  grid is the game's label (`GetLocalizedString` = `Text_ById` of row +0x08) with the cursor
  weapon's name. The editor grid has no equipped highlight (its flag is 0), so the overlay no
  longer draws an outline there either. Setting `native_pages` covers both screens.

Test (NTSC-U, 24 icon slots, Test Rifle + Test Lobber + Blaster owned, Lobber at its top level):
1. Weapons page 2, Quick Select editor page 2, the editor's ring and the in-game wheel: each
   weapon's icon should look the same on all four (the Lobber in the same tint everywhere).
2. Editor page 2: the game's name under the grid follows the cursor; Cross still puts the weapon
   in the ring; no outline on any cell.
3. Leave the editor, play: held weapon, wheel and HUD as before.
Log: `quick select editor page 2: row 33 exists set (was 0)` / `put back`, `quick select editor
page 2: the game draws cell 0 as ...`, `ring/wheel: custom slots coloured by their own weapon's
look version`. A line `a 33 call off the cells` means the editor's spacing guess is wrong.

### 0.44.0 result (19 Dec): PASS

Editor page 2 is drawn by the game and matches the ring: each weapon has the same icon and tint
in both (the top-level Lobber in its look's colour on both), with game-drawn XP bars (user:
"looks good").

## 0.45.0: per-slot XP bars on the ring and wheel (rest of step 4)

User (19 Dec): the custom slots' XP bars were missing on the in-game wheel and the editor's ring.
Right after `Item_Colors` both drawers set the slot's bar full (100/100) and then, only if the
slot's row exists (+0x00), take its max from row +0x6C and its value from `xp[item] >> 5`. Row 33
is kept inactive, so the wheel showed every custom bar full in the default colour; on editor
page 2 (row 33 marked existing since 0.44.0) the ring read row 33's step and the discarded
xp[33], so the bars came out empty.

Now, for a custom slot's call (one hidden bar), the hook also sets row 33 +0x00 = 1, +0x6C = the
weapon's span to its next level (0 at its top level: the bar stays full, as for a maxed weapon)
and xp[33] = its progress << 5, and puts all three back at the next `Item_Colors` call (the
wheel's trailing call for the selected item comes straight after its 8 slots), at each tick
boundary and each frame.

Test (NTSC-U): weapons at different XP (one at its top level). The in-game wheel and the editor's
ring should show each custom slot's own XP bar, the same as on the Weapons page and editor page
2. Then play on: kill something with a custom weapon (its XP should still rise), check the
vendor still doesn't list item 33 by itself, save and load.
Log: `ring/wheel: custom slots get their own weapon's colour and XP bar (slot ...)`.

### 0.45.0 result (19 Dec): PASS (user: "that worked well").

Tabled for later (user, 19 Dec): letting a mod give XP itself (a service `add_xp(weapon,
amount)`, or a per-kill callback choosing the amount). Today a kill gives the game's own XP for
that enemy times the weapon's `xp_scale`.

## 0.68.1 (25 Dec): every custom cell lit with all stock weapons owned

- User: "it highlights every custom weapon on every page". Their NTSC-U logs (0.68.0) say "no stand-in id
  found, every custom cell stays lit"; the PAL ones of the same day found id 9.
- Cause: since 0.36.1 the stand-in had to be a weapon that is **not owned** (with ammo 0 and a next level).
  A save that owns every weapon has none. Not the weapon pages (0.65.0) or page groups (0.68.0).
- The draw tests ownership before `Item_Colors` (docs/20, step 2), so an owned weapon can stand in too.
  One not owned is still taken first; else the owned one that fits best. Its ammo and XP-to-next word are
  changed only if the cell needs it, and put back at the next `Item_Colors` or before anything else in the
  next tick.

Test: on that save, a custom weapon in hand, Weapons screen page 2 and on: only that weapon is lit, the
other cells' XP bars and red (empty) backdrops are right, and page 1's ammo counts are as before.
