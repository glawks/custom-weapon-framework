# 31. Page groups (0.68.0)

Status: built and unit tested. The user reported the pages tested in
the game on 25 Dec 2026, and that 0.68.0 "worked well" on PAL, without noting the steps.

A weapon mod can name a page for its weapons (`page_group` in `service.h`). Several mods, by different
people, can name the same one.

## Rules

One piece of code lays out all three screens: `pages_by_group` in `src/core/page_groups.hpp`, with 24
cells a page on the Weapons screen and in the Quick Select editor, and 64 entries at the vendor.

- Page 1 stays the game's own.
- Each group starts a page, in the order the groups were first registered, and goes on to more pages when
  full. That order is over all registered weapons, not only those shown, so buying a weapon does not move
  its group to another page.
- Weapons without a group share pages of their own after the groups', with no name in the page line. A
  group's page never shows them, even when it has room, so a player with a big pack can see where a
  weapon is from.
- Capitals, spaces, `-` and `_` don't count when names are compared.
- At the vendor each group has its ammo first, then its weapons for sale.
- The page line shows the group: `L2  < Page 2/3: RaC3 >  R2`.

## Compatibility

`page_group` is at the end of `orw_weapon_desc`: mods built before it have no group, and frameworks from
0.59.0 on ignore it. `orw_menu_page` got `group` at its end; `menu_page` still takes the 0.63.0 size.

## To check in the game

1. Developer mode, **Extra test weapons** 60, **Extra test weapons have page groups** on, restart, on a
   save you don't mind changing. On the Weapons screen page 2 is Group A (Test 01, 03, 05, ...), which
   goes on to page 3, then comes Group B (Test 02, 06, ...). The rest (Test 04, 08, ..., and your own
   weapons without a group) are on the last page or pages, which have no name.
2. The same in the Quick Select editor. Put a weapon from a Group B page in a slot.
3. **Extra test weapons are for sale** on, restart: the vendor's pages have the same groups. Buy one from
   Group B: its ammo is on the same page.

## Earlier results, NTSC-U, 24 Dec 2026

- 0.66.0 and 0.66.1, 77 weapons: Weapons screen pages 2 to 5 and three vendor pages worked.
- 0.67.0: 32 by 32 icons look much better than 16 by 16; 64 by 64 drew without faults but made no visible
  difference with 32 by 32 pictures.
