# 24. Release plan: PAL, NTSC-U v2.00 and Expanded Quick Select

User, 19 Dec 2026: PAL and v2.00 support are release blockers for a general release, and
compatibility with Expanded Quick Select (EQS, the user's own mod) is a requirement. Plan only;
each step is built after approval, as before.

## Where things stand

The core (registry, proxy id 33, hand swapping, ammo, XP and levels, save data) runs on all three
discs: Phases 3 and 4 passed on NTSC-U v1.01, PAL and v2.00. Everything built since then is gated
to NTSC-U v1.01 (`g_disc->version == "ntsc"` in main.cpp), because it uses addresses only
checked there:

| Feature | NTSC-U-only inputs |
|---|---|
| Quick select slots per weapon, wheel names/colours/XP (Phase 5) | wheel cache 0x1B18D4/0x1B18D0, page index 0x1A8D48, closed selection 0x1B1900, HUD element 3 0x255330, last-held 0x1A7A04, XP bars resident+0x36F28 |
| Weapons screen and editor page 2 (docs/18, 21) | game mode 0x1A8BB0, pause state 0x1F2840, pause pages 0x259D40/0x25A058, grid 0x259F58, arena pointer 0x1A8CFC, Weapons object arena+0x39590, editor object arena+0x3A388 and their field offsets, panel/cell constants, `func_00336B98` meter_set_value, menu sound `func_002E5E58` |
| Weapon pictures (docs/22) | picture stream 0x259E70, stock picture layout |
| Vendor entries, preview model, ammo (docs/19) | vendor state 0x21F240, preview pose table L00 0x28D900, `func_002833F0`, visited flags 0x1A7BC8 |
| Icons (docs/23) | HUD state/tables 0x1B1888, pool 0x1B1880/84, `hud_alloc_mem` func_0028B2B8 |

The SDK's hook points (Item_Colors, Vendor_*, Text_ById, Item_Give, ...) exist on all three discs
(`openrac/games/rac2.h`), so no hook is missing; only addresses and offsets are.

## How each address is found on PAL and v2.00

1. `OpenRAC/port/game/rac2-{pal,ntsc2}/release/release_names.json` maps each v1.01 name to the
   release's. Checked today: it resolves most of ours, e.g. on v2.00 grid 0x259F58 -> 0x259F38,
   picture stream 0x259E70 -> 0x259E50, icon tables 0x1B1888 -> 0x1B1808, vendor 0x21F240 ->
   0x21F1C0, closed selection 0x1B1900 -> 0x1B1880, visited flags 0x1A7BC8 -> 0x1A7BD0; on PAL
   game mode 0x1A8BB0 -> 0x1A8C60, arena pointer 0x1A8CFC -> 0x1A8DAC, visited flags -> 0x1A7C50,
   and every function we call (e.g. menu sound -> func_002E6C28 PAL, func_002E6C90 v2.00).
2. PAL's level-program globals are mostly not in that map. EQS 2.0.2 (which runs on all three
   discs) already uses PAL values for several: wheel cache 0x1B18D4 and HUD elements 0x255330
   are the same as NTSC-U there, pause state 0x1F2840 too. The rest come from the PAL decomp
   (`rac2-decomp/src/pal/game/...`, e.g. the Weapons grid draw is 00349AB8-grid-g8.c).
3. Offsets inside the resident arena differ: EQS's editor object is arena+0x3A388 on NTSC-U,
   +0x3A570 on PAL, +0x3A4C0 on v2.00. The Weapons object (+0x39590), the XP bars (+0x36F28)
   and the field offsets inside both objects must be read from the PAL/v2 decomp functions
   (radial_menu_draw_info_left, item_grid_menu_draw and so on), not assumed.
4. Functions marked `func_V1_...` in the map are changed in that release (e.g. v2.00's Weapons
   grid draw): their decomp must be read again for changed offsets or constants.
5. Layout constants measured on screen (panel offsets, overlay text places) should be the same
   (same 512x448 layout), but PAL runs at 50 Hz: tick-based timings (grace windows, fades) are
   already scaled by `tick_seconds` in the core; menu code will be checked for 60 Hz constants.

## Steps

**A. PAL and v2.00** (no EQS change)

- A1. All menu/vendor/icon/picture addresses and offsets move into `discs.hpp`, one row per
  disc, with the source of each value noted; NTSC-U behaviour unchanged. Function names per disc.
- A2. A read-only check build for PAL and v2.00 (like the Phase 1 id probe): logs whether each
  address holds what it should (grid holds the stock ids, icon header sane, pause page pointers
  match, vendor count sane, picture stream states 0..4, arena objects' panels in range). You run
  it once on each disc and send the log.
- A3. Turn features on per disc, one group a test: Phase 5 quick select and wheel; Weapons and
  editor page 2; pictures; vendor; icons. Each group needs a short in-game test on PAL and v2.00.

**B. EQS compatibility**

Today the framework's own quick select upkeep (setting `quick_select`) and EQS both write the
8 quick select slots, and EQS would see a custom slot as the vanilla item 33. The framework
already decided (18 Dec) to keep one wheel and let EQS show custom weapons through an optional
service.

- B1. Framework (service v1, appended): `slot_weapon(slot)` / `set_slot_weapon(slot, weapon)` so
  whoever fills the slots says which custom weapon a 33 slot means, and `claim_quick_select()` so
  the framework stops its own slot upkeep (and its save trailer) while EQS owns the slots. The
  wheel's per-slot icon, name, colour and XP bar keep working because they read the slot's weapon.
- B2. EQS (its own repository, a branch and PR there): finds `openrac-weapons/registry` in
  on_mods_loaded if present (never required); lists owned custom weapons in its pages by the
  framework's string id; projects one into a slot as 33 plus `set_slot_weapon`; keeps them in its
  save data by string id; `sync_inventory` treats 33 as the framework's. Without the framework
  EQS works as now; without EQS the framework works as now.
- B3. Tests: EQS on/off with the framework on, on all three discs once A is done.

## Order and risks

Suggested order: A1 and A2 first (mechanical, read-only on the new discs, nothing changes on
NTSC-U), then B1+B2 on NTSC-U while you test A3 groups, then the B tests on PAL/v2.00.

Risks: PAL arena offsets and changed (`V1`) functions may hide small layout changes; icon pool
sizes differ per disc and level (the batch already checks room); v2.00 text ids in rows are
shifted (we read them from the row, so fine); the brief's rule that the framework never depends
on EQS stays (B is optional both ways); B2 changes EQS, which the brief allows only with your
explicit approval.

## A1 + A2 built: 0.46.0

- A1: `discs.hpp` gains `Disc::Ui` (one row per disc: 20 globals, the L00 pose table, the three
  arena objects, the Weapons object's four fields, five function names) and `editor::` (the
  editor object's fields, the same on all three: their radial_menu_draw_info_left read the same
  offsets). Every menu, wheel, vendor, picture and icon address in the code now comes from it;
  `Ui::features` switches the groups on per disc (NTSC-U v1.01: all; PAL, v2.00: none yet).
  NTSC-U behaviour is unchanged.
- Values found for PAL / v2.00 (boot numbering, what `relocate` takes): game mode 0x1A8C60 /
  0x1A8BB0, arena pointer 0x1A8DAC / 0x1A8D04, pause state 0x1F2840 / 0x1F27C0, Weapons page
  0x259D40 / 0x259D20, editor page 0x25A058 / 0x25A038, grid 0x259F58 / 0x259F38, picture stream
  0x259E70 / 0x259E50, icon tables 0x1B1888 / 0x1B1808, vendor 0x21F240 / 0x21F1C0, wheel as in
  EQS; arena objects: Weapons +0x39620 on both (NTSC-U +0x39590), editor +0x3A570 / +0x3A4C0;
  Weapons object fields (icon, panel, cursor) +0x3C8/+0x4E8/+0x574 on PAL and +0x318/+0x438/+0x4C4
  on v2.00 (NTSC-U +0x378/+0x498/+0x4FC); meter +0x1C8 on all.
- A2: `disc_check.hpp`, read only, runs on a disc with no groups on (or with setting
  `disc_check`). Each check logs `disc check <name>: PASS/FAIL (values)` once: the five functions,
  arena pointer, visited flags (the level being played is marked), last held item, icon tables and
  HUD pool, wheel cache = quick select slots, wheel open (HUD element 3), closed selection, the
  pause pages seen, Weapons grid (24 stock ids), Weapons panel/cursor/icon widget/XP meter,
  picture stream, editor panel and fields, ring XP bars, vendor list, preview pose table.

Test (PAL, then v2.00; a save with a few weapons in quick select):
1. Load the save, play a few seconds, open and close the quick select wheel.
2. Pause: Weapons screen, move the cursor about; then the Quick Select editor, move about.
3. Visit a vendor and scroll its list.
4. Send the log lines starting `disc check`. (Optional: the same on NTSC-U v1.01 with the setting
   on, as the comparison: everything should pass there.)

### A2 run 1: PAL (19 Dec, 0.46.0)

PASS: all five functions, arena pointer (0x1A90CC -> 0x1FB8000), last held, icon tables (90
icons, first key 0xEAA9), HUD pool (17488 free on level 2), wheel cache = quick select, closed
selection, wheel open (HUD element 3), visited flags, Weapons page recognised (relocated 0x284C20),
Weapons grid 24/24 stock ids, panel (250, 207, as NTSC-U), cursor, icon widget, XP meter, picture
stream (256x256), vendor list (4 entries, kinds right).
FAIL: preview pose table, but the check was wrong: it read the turn's w (+0x0C, 0 by design), not
the size (+0x1C). Fixed in 0.46.1. Not yet seen: the Quick Select editor (not opened).
Also seen: on PAL the core already shows custom weapons in the wheel (Phase 3/4 work), with the
Phase 5 extras off, as expected.

### A2 run 2: PAL (19 Dec, 0.46.1): every check PASS

Editor recognised (relocated page 0x284F38), editor panel (250, 200, as NTSC-U), fields (side 0,
ring 0, cursor 0,0, item 30), ring XP bars 8/8; preview pose table (Lancer size 2.8, Gravity Bomb
2.4). Together with run 1, all PAL addresses in Disc::Ui are confirmed. v2.00 next.

### A2 run 3: v2.00 (19 Dec, 0.46.1): every check PASS

All five functions, arena pointer (0x1A9054 -> 0x1FB8000), last held, icon tables (90 icons), HUD
pool (11296 free), closed selection, wheel open, visited flags, Weapons page (relocated 0x285370),
grid 24/24, panel (250, 207), cursor, icon widget, XP meter, picture stream, editor (relocated
0x285688), editor panel (250, 200), fields, ring XP bars, vendor list (11 entries), preview pose
table (2.8 / 2.4).
One early FAIL then PASS: "wheel cache = quick select" right after the save loaded (slots 3 and 4
held 33 from the core's slot restore while the game's wheel cache was still empty for them, since
the Phase 5 extras that rebuild it are off on v2). Later it passed. Not an address problem.
With runs 1 to 3, every Disc::Ui address is confirmed on PAL and v2.00. Next: A3.

## A3 group 1: the wheel on PAL and v2.00 (0.47.0)

Each part of the menu code now checks its own group (before, all of it hung on "any group on"):
the Weapons/editor page 2 object on kUiPages, the weapon picture on kUiPictures, the vendor hooks on
kUiVendor, framework icons on kUiIcons, the Item_Colors hook on kUiWheel or kUiPages (slot colours
and XP bars need only kUiWheel), Text_ById on kUiVendor or kUiPages. PAL and v2.00 get kUiWheel:
- custom weapons kept per quick select slot, the wheel's cache rebuilt for them (icons are still
  the look's: framework icons are group 5);
- the wheel follows the closed selection, so picking a custom slot binds that weapon;
- the last held item is kept off 33 in saves;
- the wheel shows the slot's own weapon's name and ammo (overlay) and its own colour and XP bar;
  the ring in the Quick Select editor shows the colours and XP bars too.
The disc check keeps running on any disc without every group on.

Test (PAL, then v2.00; a save with two or more custom weapons owned):
1. Equip two custom weapons from the OpenRAC menu, one after the other: each goes into an empty
   quick select slot (editor page 2 is group 2, still off). Open the wheel: each custom slot shows its own name, ammo, colour and XP bar.
2. Pick each custom slot: that weapon comes to hand and fires as itself.
3. Save, load, then restart the game and load: the slots keep their weapons, no load error.
4. Send the log (lines with "wheel", "quick select", "ring/wheel" and "disc check").

### A3 group 1 run: PAL (19 Dec, 0.47.0): PASS

Two custom weapons in slots 2 and 3; picking each from the wheel switches to it and it fires;
save, load and a restart keep both slots and put the weapon back in hand; colour and XP bars per
slot (a max-level weapon's bar shows full). The early "wheel cache" FAIL right after the load is the
cache being rebuilt, as on v2.00; it passes a moment later. Seen: the wheel's name and ammo were
overlay text (on NTSC-U too, since 0.19).

### 0.48.0: wheel name and ammo written by the game (all discs with the wheel group)

weapon_wheel_draw (0028BDB0-wheel-g8.c) writes the slot's name with GetLocalizedString(row
+0x48) and, only for a row that is active (+0x00) and uses ammo (+0x88), "ammo[n]/row +0x8E".
Row 33 is inactive (kept out of vendor and menus), which is why the game never wrote ammo for a
custom slot. Now, while the wheel points at a custom slot:
- the name id is no longer blanked; the Text_ById hook answers row 33's name id with the slot's
  weapon's name (text slot 0x7F13);
- row 33 is active, +0x88/+0x8E say the weapon's ammo and max, ammo[33] its ammo;
- all of it is put back at the start of the next tick, before the backend's tick (a choice made
  as the wheel closes rebinds row 33 there).
Setting wheel_native_text (default on); off gives the old overlay text.
Test (any disc): open the wheel over each custom slot and a stock one: the game's own font and
layout, right name and ammo, red ammo at 0; pick a slot and check the weapon in hand has its own ammo
(no ammo carried over from the slot that was hovered).
0.48.0 run (19 Dec): PASS. The game writes "Test Lobber" (split over two lines as its own names)
and "20/20" in its own font; the HUD shows the same ammo.

### A3 group 1 run: v2.00 (19 Dec, 0.48.0): PASS, one fix

Slots 3 and 4, switching both ways, save/load, back in hand after the level start, native name and
ammo. One "exception in Text_ById: bad function call" at the first wheel name: the vendor object's
text slots log through its `log`, which was only set with the vendor group. 0.48.1 sets it on every
disc. (The early "wheel cache" FAIL after the load is the cache rebuild, as before.)

## A3 group 2: Weapons and editor page 2 on PAL and v2.00 (0.49.0)

PAL and v2.00 now have kUiWheel | kUiPages (also carries the 0.48.1 fix). Every address the pages
use passed the disc check (grid, panel, cursor, icon widget, XP meter, editor panel and fields).
Icons on page 2 are the look's (framework icons are group 5); no custom picture yet (group 3).
Test (PAL, then v2.00):
1. Pause, Weapons screen, R2: page 2 shows the custom weapons drawn by the game: per-cell XP bars,
   only the weapon in hand outlined, name and ammo under the cursor. L2 back to page 1.
2. Cross on a custom cell (equips it after unpausing).
3. Quick Select editor, R2: page 2 grid; put a custom weapon on the ring; L2 back; leave and play:
   the slot holds that weapon.
4. Send the log (lines with "page 2", "quick select editor").
0.49.1: the overlay's outline was still drawn over the native page in one case: a stock weapon in
hand and a custom cell picked with Cross (equipped on unpausing), so a thick outline appeared off
the game's cell. It is now never drawn over a page the game draws; the game's own outline moves to
the custom weapon once it is in hand.

### A3 group 2 run: PAL (19 Dec, 0.49.0): PASS

Weapons page 2 drawn by the game (stand-in id 9 for unlit cells), L2 back, Cross picks (in hand on
unpausing, from the Lancer in hand: the case that showed the overlay outline, fixed in 0.49.1);
editor page 2 drawn by the game, both weapons moved onto the ring (slots 4 and 5), row 33 exists put
back, and the wheel then switches to them.

### A3 group 2 run: v2.00 (19 Dec, 0.49.1): PASS

Weapons page 2 and editor page 2 drawn by the game, L2 and leaving put row 33 back, editor puts
both weapons on the ring (slots 3 and 4), the wheel then binds and switches to them.

## A3 group 3: weapon pictures on PAL and v2.00 (0.50.0)

PAL and v2.00 now have kUiWheel | kUiPages | kUiPictures. The picture stream address passed the
disc check on both (state 2, 256x256).
Test: Weapons screen page 2, cursor over each custom weapon: its own picture (sharp, the frame's
cut corners kept), the stock picture back on page 1 and after leaving. Send lines with "picture".

### A3 group 3 run: PAL (19 Dec, 0.50.0): PASS

Pictures painted into whichever buffer is shown, 6841 see-through texels kept, sharp 1024 picture
taken by the port, stock picture given back on page 1.

### A3 group 3 run: v2.00 (19 Dec, 0.50.0): PASS

Same as PAL (buffers 0 and 1, see-through texels kept, sharp picture, stock picture given back).

## A3 group 4: vendor on PAL and v2.00 (0.51.0)

PAL and v2.00 now have every group but icons. The vendor list, preview pose table and visited
flags passed the disc check; the hooks (Vendor_BuildList, Price, DrawList, Item_VersionColor,
Item_Give) are the SDK's own per disc; the preview's stock mesh is read from the port's
port/<version>/level_NN/mobys.
Test (a save that does not own one test weapon; the Lobber is gated to after Siberius by the
test_lobber_planet setting):
1. At a vendor: the custom weapon is in the list with its name, price, description and 3D preview
   (upright, spinning on the spot, clear of the text).
2. Buy it: bolts taken, the entry goes, the weapon is owned (in hand after).
3. With it owned and short of ammo: its ammo entry, buy ammo.
4. Send lines with "vendor".
v2.00 vendor run (19 Dec, 0.51.0): PASS (user). The Blaster stays NTSC-U v1.01 only: its PAL/v2
port is left to RACRL's authors (user, 19 Dec), not a framework blocker.

## A3 group 5: framework icons on PAL and v2.00 (0.52.0)

Every group is now on for all three discs. The icon tables, HUD pool and hud_alloc_mem passed the
disc check on both. The disc check no longer runs by itself (features == kUiAll everywhere; the
setting disc_check still turns it on).
Test (PAL, then v2.00): load a save, then the wheel, the editor ring, Weapons and editor page 2 and
the vendor list show each custom weapon's own icon; after a level change too. Send lines with
"icons".

### A3 group 4 run: PAL (19 Dec, 0.52.0): one fault

The PAL vendor shows the description ("Test Rifle: Phase 4 test: ...") in the name box as well as
the top bar; v2.00 shows the name there (user's screenshots). Preview, pose (Lancer 2.8, Gravity
Bomb 2.4) right. The Text_ById slots are the port's on PAL too (rac2-pal libraries.tsv wraps
func_002898E8 with host/options.c), so either the PAL name box asks another id or the two slots
share a buffer. 0.52.1 logs, once each, the text ids the vendor asks while our entry is under the
cursor and each slot's address.
0.52.1 PAL log: row 33 (copy of the Lancer's row) has name id 0xA55 and description id (+0x46) 0;
the vendor asked ids 0, 0x114E, 0x1125, 0xB60, 0xBDA, never 0xA55. So the PAL name box asks id 0
as well, and our answer to the description id (0) went to both. Slots are distinct (slot 1 at
e02e3a50). 0.52.2 (a guess to confirm): when the description id is 0, id 0 asked inside the list's
draw (Vendor_DrawList) gets the name, outside it the description; the log line now says which.
0.52.2 did not help (the name box is not in the list's draw). Cause, from the decomp
(DrawVendorPurchasePrompt, 002FB8D0 PAL / 002F9BC0 NTSC): the box under the preview names a weapon
entry with GetLocalizedString(row +0x08, int); the top bar uses row +0x46. On PAL the Lancer row's
two are both 0, so they cannot be told apart by id. 0.52.3: when +0x08 equals +0x46, row 33 gets the
text slot ids (0x7F10 name, 0x7F11 description) while our weapon entry is under the cursor; the
words go back after (only if the row still holds ours). NTSC-U and v2.00 rows have distinct ids, so
nothing changes there. The 0.52.2 guess is removed.
0.52.3 run (PAL): name box right, but the description showed for a moment first (the swap ran
each tick, after the first frame drew). 0.52.4 swaps at the first text the game asks for a newly
chosen entry (inside the Text_ById hook) and answers that ask with the description (the top bar is
set once per entry; the name box is drawn again next frame).
0.52.4 run (PAL): still a flash, so the first ask is the name box: 0.52.5 answers it with the name.
0.52.5 run (PAL): PASS, name box right with no flash, description in the top bar.
PAL: buying and ammo work, framework icon shows in quick select. The ammo entry showed the description in place of "<name> Ammo" (the prompt builds it from row +0x08 too); 0.52.6 swaps the ids for our ammo entries as well.
0.52.6 run (PAL): ammo entry reads "<name> Ammo": PASS. New: page 2 sometimes empty (no icon, no
"the game draws cell" line) though Cross still picks. Cause: nothing bound (the weapon was bought
and not equipped, none in quick select), so row 33 was unowned and the grid draws unowned cells
empty; once equipped it showed. Not PAL-specific. 0.52.7: page 2 binds its first weapon for show
when nothing is bound (ProxyBackend::bind_for_menu) and unbinds it when page 2 closes unless it was
equipped since, so no quick select slot is handed out for just looking.
Open (user, 19 Dec, all discs): a stock weapon picked on the Weapons screen is lit at once; a custom
one only after the menu is reopened. The grid lights the cell whose id is the item in hand; a custom
pick is equipped when play resumes, so with a stock weapon in hand nothing matched. 0.52.8: while
drawn, the picked custom cell takes the id of the item in hand (put back with the stand-ins at the
next Item_Colors call or tick). Its empty-ammo backdrop then follows that item's ammo for the frame.
0.52.8 run: PASS (user, 19 Dec). The user reported this as the only bug left after testing 0.52.7
on the discs, so A3 is complete: every feature group is on and passes on NTSC-U v1.01, PAL and
NTSC-U v2.00 (the Blaster example stays NTSC-U v1.01 only, left to its authors). Next: B (EQS).

## B built (19 Dec)

B1 (openrac-weapons 0.53.0) and B2 (EQS 2.1.0 branch `claude/framework-weapons`) are built. The design,
risks and test steps (B3) are in [25-eqs-integration.md](25-eqs-integration.md).
