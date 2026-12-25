# 28. Icon slots in OpenRAC's mod memory (0.64.0)

Status: works in the game (NTSC-U, 24 Dec 2026): 32 slots in mod memory on Maktar and, after travelling,
on Endako, with the HUD pool unchanged on both (17,488 and 9,648 bytes free). With 77 weapons (0.66.0) the
Weapons screen turned through pages 2 to 5 with the 32 slots swapped for each. No test
recorded yet: a savestate and v2.00. The user reported the pages tested in
the game on 25 Dec 2026, and that 0.68.0 "worked well" on PAL, without noting the steps.

## What changed

OpenRAC PR [1466](https://git.openrac.dev/OpenRAC/OpenRAC/pulls/1466) (interface 1.43) added
`guest_block(name, size, align)`: a block of the game's own RAM (0xA0000 to 0xFF000, 380 KB shared
by all mods) that level loads leave alone. The framework now keeps its 32 icon slots (24 in 0.64.0) and its copy of
the icon tables there. Before (docs/23) both came out of the level's HUD pool, which has 9,648 bytes
free on Endako, so a crowded level could have fewer slots.

| Block `hud-icons` | Bytes |
|---|---|
| Header: which run painted it, slot count, each slot's weapon | 256 |
| Shared palette | 1,024 |
| 32 slot textures of 16 by 16 | 8,192 |
| Our copy of the icon tables (about 4.7 KB used) | 12,288 |
| Total | 21,760 (6% of the 380 KB) |

The HUD pool is not touched any more. The slots are still 16 by 16 stand-ins that the port draws from
the 128 by 128 picture (larger since 0.67.0, docs/30, as are the sizes below); nothing changes in how icons look.

## How it works

- The game makes its own tables again on each level load, so after a load, in play, the framework
  copies them into the block with the slots added and points the game at the copy.
- Each weapon keeps the slot it had, and all slots are painted again at that point.
- The address is asked for every tick. The block's header is compared with what the framework
  remembers, so after a savestate (which brings the memory back, perhaps from another run) the slots
  are painted again, or the tables put in again.
- Without `guest_block` (an OpenRAC before PR 1466), or when the mods' memory is full, the HUD pool
  is used as before.
- The manifest still asks for interface 1.42, so the mod loads on both.

Code that reads the icon tables has to accept addresses from 0xA0000 (`icon_store::game_address`);
a check for "0x100000 and up" takes them for bad pointers.

## More than 24 weapons (0.65.0)

- **Pages.** The Weapons screen and the editor have as many custom pages as the owned weapons need,
  24 a page (`Pages::custom_pages`; by group since 0.68.0, docs/31). L2/R2 turn one page at a time and stop at the ends. Turning
  between custom pages only rewrites the grid's cells (`Pages::fill`); row 33 and the rest stay as they
  were set up on entering page 2.
- **Swapping.** Every tick, in menus too, the slots go to the most wanted weapons, the page being
  shown first (in the editor, after the 8 on the ring). A swap is 256 bytes, and the game uploads the
  textures again each frame.
- **32 slots**, since the editor shows a page and the ring at once.
- **Sharp pictures.** The port takes 64 pages and 64 MB from a mod, all in one call. Up to 40 icons
  are given once; with more, the ones in the slots, given again before each swap. Of the weapon
  pictures (3 MB each) the last 12 shown are kept.
- The vendor's list held 64 entries in all, weapons and ammo; it has pages since 0.66.0 (docs/29).

## SDK

`sdk.lock` moved from 1.42.4 to 1.42.6, the first with `guest_block`. OpenRAC no longer publishes SDK
zips: a release is a git tag, so `tools/fetch_sdk.py` is the SDK template's new one, which needs git. Ours gets the files in one
request: the template asks for each alone, which took 90 seconds and failed on Windows.

## Tests

`tests/icon_store_test.cpp` runs the slots against a made-up game memory with Endako's figures: 32
icons in the block with the HUD pool untouched, a level load, 72 weapons swapped by page and back,
savestates from before the install, from the same run and from another run, and the fallbacks. `tests/menu_pages_test.cpp` turns the pages on
a made-up pause menu.

## To check in the game

Needs an OpenRAC build with PR 1466 (after 23 Dec 2026, 18:16 UTC).

1. Endako with your weapons owned. The log says `icons for level 3 (stand-ins 16x16): 32 slots for N
   weapons in mod memory`, with the HUD pool free the same before and after.
2. Icons on the wheel, HUD, Weapons page 2, editor page 2 and vendor.
3. Travel to another level and back: the icons are still there.
4. Save, load, and a savestate if you use them.
5. Pages: turn on Developer mode, set **Extra test weapons** to 60 and restart, on a save you don't
   mind changing. The Weapons screen should say `Page 1/4` or `1/5` (your own weapons count too). R2
   to the last page and L2 back: each cell shows its own number, name and ammo. Pick one from a later
   page, then put one in a quick select slot from the editor.
6. With 24 or fewer owned, there is only page 2.
