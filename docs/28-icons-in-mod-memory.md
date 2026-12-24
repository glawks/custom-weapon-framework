# 28. Icon slots in OpenRAC's mod memory (0.64.0)

Status: built and unit-tested; not yet tested in the game.

## What changed

OpenRAC PR [1466](https://git.openrac.dev/OpenRAC/OpenRAC/pulls/1466) (interface 1.43) added
`guest_block(name, size, align)`: a block of the game's own RAM (0xA0000 to 0xFF000, 380 KB shared
by all mods) that level loads leave alone. The framework now keeps its 24 icon slots and its copy of
the icon tables there. Before (docs/23) both came out of the level's HUD pool, which has 9,648 bytes
free on Endako, so a crowded level could have fewer slots.

| Block `hud-icons` | Bytes |
|---|---|
| Header: which run painted it, slot count, each slot's weapon | 128 |
| Shared palette | 1,024 |
| 24 slot textures of 16 by 16 | 6,144 |
| Our copy of the icon tables (about 4.5 KB used with 24 slots) | 12,288 |
| Total | 19,584 (5% of the 380 KB) |

The HUD pool is not touched any more. The slots are still 16 by 16 stand-ins that the port draws from
the 128 by 128 picture; nothing changes in how icons look.

## How it works

- The game makes its own tables again on each level load, so after a load, in play, the framework
  copies them into the block with the 24 slots added and points the game at the copy.
- Each weapon keeps the slot it had, and all slots are painted again at that point.
- The address is asked for every tick. The block's header is compared with what the framework
  remembers, so after a savestate (which brings the memory back, perhaps from another run) the slots
  are painted again, or the tables put in again.
- Without `guest_block` (an OpenRAC before PR 1466), or when the mods' memory is full, the HUD pool
  is used as before.
- The manifest still asks for interface 1.42, so the mod loads on both.

Code that reads the icon tables has to accept addresses from 0xA0000 (`icon_store::game_address`);
a check for "0x100000 and up" takes them for bad pointers.

## More than 24 weapons

Icons can be swapped in and out. Every tick, in menus too, the slots go to the most wanted weapons;
a swap is 256 bytes, and the game uploads the textures again each frame. From 0.64.0 the weapons on
the page being shown come first (in the Quick Select editor, after the 8 on the ring).

Limits found while looking into it:

- The Weapons screen and the editor have one custom page: `Pages::show` lists the first 24 owned
  weapons and there is no page 3. The icons are ready for more pages; the menus are not.
- The editor shows a full page and the ring at once, up to 32 different weapons. With 24 slots, up
  to 8 cells would then show their look's icon. 32 slots would cost 2 KB more (`kBlockSlots`).
- The port takes at most 64 sharp pictures from a mod, and 64 MB. Each icon is one; each weapon
  picture (1024 by 1024) seen on the Weapons screen is another, 3 MB each. After about 20 different
  weapon pictures in one run, new ones are no longer drawn sharp. The icons are not affected.

## SDK

`sdk.lock` moved from 1.42.4 to 1.42.6, the first with `guest_block`. OpenRAC no longer publishes SDK
zips: a release is a git tag, so `tools/fetch_sdk.py` is the SDK template's new one, which needs git. Ours gets the files in one
request: the template asks for each alone, which took 90 seconds and failed on Windows.

## Tests

`tests/icon_store_test.cpp` runs the slots against a made-up game memory with Endako's figures: 24
icons in the block with the HUD pool untouched, a level load, 40 weapons swapped by page and back,
savestates from before the install, from the same run and from another run, and the fallbacks.

## To check in the game

Needs an OpenRAC build with PR 1466 (after 23 Dec 2026, 18:16 UTC).

1. Endako with your weapons owned. The log says `icons for level 3 (stand-ins 16x16): 24 slots for N
   weapons in mod memory`, with the HUD pool free the same before and after.
2. Icons on the wheel, HUD, Weapons page 2, editor page 2 and vendor.
3. Travel to another level and back: the icons are still there.
4. Save, load, and a savestate if you use them.
