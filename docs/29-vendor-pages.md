# 29. Pages at the vendor (0.66.0)

Status: works in the game with two and three pages (0.66.1, NTSC-U, 24 Dec 2026). No test
recorded yet for PAL and v2.00, nor for the 0.66.2 planet rule below. The user reported the pages tested in
the game on 25 Dec 2026, before the 0.68.0 release, without noting discs or steps.

Run 1 (0.66.0, NTSC-U, Endako): `Page 1/2` with the game's 11 entries, 4 custom entries on page 2,
turning both ways, buying Test Rifle for 5,000 bolts, and ammo for two custom weapons. One fault: with the
Acid Lobber in use, the bought Test Rifle did not go in hand. The game equips item 33 after a purchase,
and that was taken for the weapon already bound. 0.66.1 puts the bought one in hand when play resumes.

Run 2 (0.66.1, NTSC-U): that fault is gone. The RY3NO (`vendor_planet` 4, Barlow) was taken away and was
not for sale on levels 2, 19 or 20, on a save that had never been to Barlow; it was sold after going
there. Only the weapon's own planet counted. Since 0.66.2 a later planet of the story counts too: levels
0 to 20 are in story order, and a level past 20 (not part of that order) still counts only for itself.

## What it does

- Page 1 is the game's own list, exactly as the game builds it. Custom weapons start on page 2: first
  the ammo of the owned ones, then the weapons for sale. A page holds the 64 entries the vendor's state
  has room for, and there are as many pages as needed.
- L2/R2, or the page keys (C, V), turn one page and stop at the ends. The "Page 1/2" line of the pause
  menu shows at the top when there is more than one page.
- Every visit starts on page 1. A page opens in its middle, as the game opens the shop, or where the
  cursor was on it earlier in the visit.
- If the game has nothing to sell, the shop opens on page 2 (its screen cannot show an empty list).

Before (docs/19), custom entries were added to the game's list, so everything shared 64 entries.

## How the list changes while the shop is open

From rac2-decomp: `OpenVendorMenu`, `UpdateShopMenuInput` (PAL and v2.00 copies),
`UpdatePurchaseMenuAndPreview`, `PrepareVendorSelectionPreview`, `BindVendorPreviewModel`,
`VendorPurchaseDialogUpdate`. The fields are at the same offsets on all three discs.

| Vendor state | Meaning | On a page turn |
|---|---|---|
| +0x00 | 0 opening, 1 up, 2 closing | only while 1 |
| +0x50 | which vendor (0 weapons, 3 armour) | only for 0 |
| +0x6C | the icon row's slide | 0 |
| +0x80 | cursor | the new page's |
| +0x84 | purchase dialog | only while 0 |
| +0x88 | the preview's model is shown | |
| +0x8C | a model is loading | the turn waits until 0 |
| +0x90 | the preview's fade | 1 (out), if a model is shown |
| +0x140, +0x740 | entries and count | rewritten |

Setting the fade to 1 is what the game does when the cursor moves: the old model fades out, and then the
game loads the one under the cursor and its text.

The turn has to wait for a model that is loading: `BindVendorPreviewModel` reads the class again from
the entry it started with (+0x70), so with other entries there it would set up one weapon's class from
another's data.

`Vendor_BuildList` runs as the shop opens and after each purchase. Its hook keeps the game's list as
page 1, collects the custom entries, and writes the page being shown. The state is cleared on opening,
so +0x00 tells the two apart. After a purchase the hook also keeps the cursor inside the page, because
the game does that only when a weapon entry is under it.

The sound is the vendor's own cursor sound: `PlayMobySound(1, 17, vendor)`, `func_002E5CF8` on NTSC-U
v1.01, `func_002E6AC8` on PAL, `func_002E6B30` on v2.00.

## Tests

`tests/vendor_pages_test.cpp` runs the pages against a made-up vendor: turning and stopping at the ends,
the waits above, 150 custom entries over three pages with none missing or twice, buying the last entry of
a page, ammo going to the right weapon, and an empty first page.

## To check in the game

1. With the weapons you have: page 1 is the game's own list with no custom weapon in it, and
   `Page 1/2` shows at the top. R2 goes to the custom weapons, L2 back.
2. On page 2, move the cursor and check each entry's icon, name, price and model. Buy a weapon and some
   ammo. Then on page 1 buy something of the game's.
3. Press R2 and L2 quickly several times, also straight after moving the cursor. The model shown must
   end up being the one under the cursor.
4. Many weapons: Developer mode on, **Extra test weapons** 72 and **Extra test weapons are for sale**
   on, restart, on a save you don't mind changing. The vendor should say `Page 1/3`. Test 01 costs 10
   bolts, Test 02 costs 20, and so on. Buy one: its ammo is then on page 2.
5. The armour vendor (Dobbo, Boldan, Snivelak or Grelbin) is unchanged and shows no page line.

Useful log lines: `vendor: N of the game's entries, custom: ...` and `vendor: page 2/3, ...`.
