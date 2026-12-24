# 23. Custom weapon icons: architecture and memory ownership

0.64.0 moved the slots out of the HUD pool: see [28](28-icons-in-mod-memory.md).

Status: milestone 1 (this document), milestones 2 and 3 being built (openrac-weapons 0.41.0,
blaster-example 0.6.0). Milestones 4 to 6 wait until milestones 1 to 3 have passed in game.

## Roadmap (user, 19 Dec 2026)

| Milestone | Work |
|---|---|
| 1 | Document the architecture and memory ownership |
| 2 | Add framework-managed icon-pixel registration |
| 3 | Migrate Blaster and verify multiple simultaneous icons |
| 4 | Probe small stand-in textures |
| 5 | Implement fixed icon slots |
| 6 | Connect quick-select changes to slot updates |

Experimental: no backward compatibility with older service layouts is kept (`set_icon` is
replaced, not kept beside the new call).

## Why this is needed

Found 19 Dec on Endako (level 3): the Blaster's icon fell back to its look's (the Mini-Nuke).
blaster-example 0.5.1 logged why: `not enough room in the level arena (9648 bytes free, 10052
needed)`. 0.5.2 cut RACRL's 4096-byte spare to 512 and the single icon fits, but the approach
does not scale: each mod that installs an icon copies the game's whole icon tables again.

## How the game finds an icon (NTSC-U v1.01)

The level's HUD header (copied into the HUD pool by `hud_load_banks`) has four tables; the
pointers to them live at relocated `0x1B1888` (level-program global):

| Offset | Table | Entry |
|---|---|---|
| +0 | header `g` | counts: +0 u16 icons n, +2 u16 frames p; cumulative palette totals at +0x18.. (bank 1..4; +0x24 = all, c), texture totals at +0x38.. (+0x44 = all, t) |
| +4 | icons | 8 bytes: u16 id, u16 frame count, u16 first frame, u8 anim mode, u8 ticks; ends with id 0xFFFF |
| +8 | frames | 4 bytes: s16 palette, s16 texture |
| +12 | textures | 8 bytes: u32 address, u16 TBP (runtime), u8 log2 w, u8 log2 h (32x32 8-bit = `0x05050000`) |
| +16 | palettes | 8 bytes: u32 address, u16 CBP (runtime); 256 RGBA in CSM1 order, alpha 0..0x80 |

`Hud_GetIconIndex` is a linear scan up to the 0xFFFF terminator (port `assets/world/hud.h`), so
key order does not matter. Bank 1 (palettes `cp = g+0x18` .. , textures `tp = g+0x38` ..) is
always resident; new palettes and textures are put at the end of bank 1 and every later
bank's index and cumulative totals move up by the number added, so `SetupGifPaging` and
`LinkHudBank` keep their ranges on menu changes (RACRL's `icons.h`, generalised).

## Where the memory comes from

The **HUD pool**: `g_hud_pool_start` (relocated `0x1B1880`, the bump cursor) and
`g_hud_pool_end` (`0x1B1884`), 0x64000 bytes, reset at each level load. Only
`hud_alloc_mem` (`func_0028B2B8`) takes from it, and only while a level loads:
`hud_load_banks` (header + bank 2), `map_setup_screen` (map pictures, 0x1000 + 0x8000 scratch),
moby context init (0x2800 + 0x1400). Nothing frees it; a new level starts it again. Icons go in
during play, after all of those, so the spare we keep is small (512 bytes).

Endako: 9648 bytes free after the level is loaded (the smallest seen so far; the other planets
the user has visited fit a ~6 KB icon with RACRL's 4 KB spare).

## Ownership (from 0.41.0)

- **The framework owns the icon tables.** Once per level load, in play, it makes one batch:
  one allocation from the HUD pool that holds every custom icon's picture and one new copy of
  the four tables with all of them added. It writes the four pointers at `0x1B1888` and the
  bank totals. No mod writes these tables any more.
- **Mods own only pixels.** A mod submits a picture (RGBA, any size; scaled to 32 by 32) with
  `set_icon_pixels`, or names a PNG in its descriptor (`icon_picture`). The framework turns it
  into 256 colours (palette in CSM1 order) and keeps it in its own memory for the whole run.
- **Keys** are the framework's: `61520 + handle` (above every stock key and RACRL's 61515).
  The framework tells its quick select, HUD row and menus which key a weapon has this level.
- **When it does not fit**, the framework installs as many as fit (owned weapons first, then by
  handle) and logs the rest; those show their look's icon on that level.

### Cost of one batch of k icons

```
pictures  2048 * k                 (1024 palette + 1024 texels each)
icons     8 * (n + k)              (the whole table, copied)
frames    4 * (p + k)
textures  8 * (t + k)
palettes  8 * (c + k)
```

Before (each mod its own copy): k * (2048 + tables). After: tables once + 2048 * k. The tables
on Endako take about 3.9 KB (5956 - 2048 for RACRL's single icon), so with 512 spare Endako
fits 2 icons in one batch ((9648 - 512 - 3.9 KB) / 2 KB), where the old way fitted 1.
The framework logs each batch: n, p, c, t, bytes for tables and for pictures, pool free
before and after. Real figures go in the test results below.

## What stays as it is

- The Weapons screen page 2 draws icons through the game's grid with each cell's key, and the
  overlay version makes overlay pictures from the tables by key: both follow the new keys.
- The quick select wheel cache and row 33's icon (+0x3C) get the weapon's key from
  `ProxyBackend::icon_of`, as with `set_icon` before.

## Limits after milestone 3 (for milestones 4 to 6)

- Memory still grows by 2 KB per custom weapon on every level; on a tight level only the first
  few fit. Milestones 4 to 6 cap it: a fixed set of icon slots (8 wheel slots + the HUD),
  repainted as the quick select changes, possibly with small stand-in textures in game memory
  and the full picture drawn by the port (`sharp_cells`).

## How to test (milestone 3)

Needs openrac-weapons 0.41.0 and blaster-example 0.6.0 (blaster-example PR 9).

1. Own all three custom weapons (Test Rifle, Test Lobber, Blaster: Custom weapons tab, grant)
   and put them in quick select.
2. On a roomy planet (Oozla, Barlow): the log shows `icons for level N: 3 of 3 installed in one
   block of ... bytes` with the pool free before and after. Each wheel slot, the HUD and Weapons
   page 2 show each weapon's own icon (the test weapons' are small copies of their pictures).
3. On Endako (level 3): expected `2 of 3 installed` and `no room for handles ...`. By the
   figures above, three icons need about 3.9 KB + 6 KB + 512 spare, which is more than the
   9648 bytes free. The weapon that did not fit shows its look's icon; weapons in quick select
   are put in first.
4. Load a save on Endako and change level: icons come back each level (one batch per load).

## Test results

### Run 1 (19 Dec, openrac-weapons 0.41.0 + blaster-example 0.6.0, NTSC-U)

Memory, from the log (the same tables on both levels: 90 icons, 222 frames, 75 palettes,
209 textures, so about 3.9 KB per copy):

| Level | Icons | Block | Pictures | Tables | HUD pool free before -> after |
|---|---|---|---|---|---|
| 9 | 3 of 3 | 10108 | 6144 | 3964 | 11296 -> 1184 |
| 3 Endako | 2 of 3 | 8032 | 4096 | 3936 | 9648 -> 1616 (the Blaster, not in quick select, shows its look's icon) |

The old way (each icon with its own table copy, RACRL's) would have used 3 x ~5.9 KB = ~17.8 KB
on level 9, which does not fit; Endako fitted 1.

Bug (in the framework's own overlay lookup, not the game's draw): the overlay could not find the
Blaster's key. The crosshair seen on page 2 is RACRL's real Blaster icon (its `hud_icon`, a
reticle), drawn correctly by the game; the game's scan (`hud_find_entry_index`) runs to the
0xFFFF terminator, without the count. The header's icon count (+0 u16) was left as it
was; `Hud_GetIconIndex` scans only that many entries, so the third new entry (past the old
count) was not found. RACRL's single icon took the old terminator's place, inside the count.
Fixed in 0.41.1: the count goes up by k.

### Run 2 (19 Dec, 0.41.1)

Level 9: 3 of 3 installed (same 10108 bytes); all three keys are now found in the tables
(`icon 61521/61522/61523 made into overlay picture`), so the count fix works. Endako: 2 of 3
again (the Blaster was not in quick select at the load). Taking the Blaster away and granting it
again on Endako put it in quick select slot 4, but it keeps its look's icon until the next level
load: the batch is made once per load (milestone 6 would follow quick select changes).

The user confirmed (19 Dec) that the crosshair is the Blaster's own icon: milestones 1 to 3
PASS on NTSC-U. (A suspected 64-uploads-a-frame limit in GetFrameTexture, func_0028E640, was
not the cause; it is still worth knowing for milestone 4: paged HUD textures are uploaded again
each frame, at most 64, and SetupGifPaging clears their VRAM places each frame.)

## Milestone 4: stand-in textures probe (0.42.0)

How the game draws a HUD icon (decomp, NTSC-U v1.01):

- `GetIconFrame` (func_0028E588): `hud_find_entry_index` scans the icon table to its 0xFFFF
  terminator; the frame is `first_frame + k`; it fails (frame 0) if the frame's palette or
  texture data word still has bit 31 (bank not linked).
- `GetFrameTexture` (func_0028E640): a palette or texture whose VRAM place (u16 at +4) is 0 gets
  one from the frame's VRAM cursor (palette 0x400, texture `1 << (2 * max(log2 w, log2 h))`)
  and is queued for upload (at most 64 a frame). Always 8 bits a texel (PSMT8, a 256-colour
  palette); the texture's size comes only from its log2 w/h bytes, and the sprite is drawn at
  the size the caller asks, with the whole texture stretched over it.
- `SetupGifPaging` (func_0027C540) each frame: clears the VRAM place of every texture at or above
  the display area and of every palette up to bank 1's total (g+0x24), so bank 1 textures
  (ours) are uploaded again each frame.

So a smaller icon texture is allowed, and many frames can share one palette. The probe (setting
"Custom icons drawn as", default 16x16) puts the icons in as stand-ins:

- one shared 256-colour palette (1 KB): index = (opacity level << 4) | colour, 16 opacity levels
  by 16 colours;
- one S by S texture per icon (S = 8, 16 or 32: 64, 256 or 1024 bytes), its opacity the
  picture's (averaged down, 16 levels) and its colours a pattern made from the weapon's handle,
  so no two stand-ins look alike;
- the port draws each from a 128 by 128 picture (`sharp_cells`, one page per icon, keyed by the
  stand-in's colours; sent with the weapon pictures' pages, since a call replaces all of a mod's
  pages). The opacity stays the stand-in's, smoothly scaled.

Cost of k icons: 1024 + S*S*k for pictures, tables as before but one palette entry. With 3 icons
at 16x16: 1792 bytes of pictures instead of 6144.

What to check: (1) the game draws the stand-ins at full icon size (wheel, HUD, page 2);
(2) the port replaces them with the sharp picture (if not, a coloured noise square shows);
(3) how the edges look at 8, 16 and 32 (the opacity is the stand-in's); (4) the memory line.

### Milestone 4 result (19 Dec, 0.42.0, 16x16 stand-ins): PASS

- The game draws the 16x16 stand-ins at full icon size, and the port replaces each with its
  128x128 picture (`drawn from a sharper picture (128x128)` for every upload). Page 2 shows all
  three sharper than the 0.41 32x32 pictures (user screenshot).
- Memory, 3 icons: one block of 5740 bytes (pictures 1792 = 1 KB palette + 3 x 256, tables
  3948). Level 9: 11296 -> 5552 free. Endako: 3 of 3 (was 2 of 3), 9648 -> 3904 free.
- Each further icon costs 256 bytes + 24 bytes of table entries; Endako would fit about 13 more.
- Gap: the framework's own overlay page 2 (setting native_pages off) reads only 32x32 pictures
  from the tables, so it shows no custom icon picture in stand-in mode (`icon ... not made:
  format 4040000`). It should read the store's own pixels instead.
- 8x8 FAILS: the port does not swap in the picture, so the stand-in's colour pattern shows,
  smoothly scaled (user screenshot). The cause isn't known; perhaps the port does not match
  textures that small. 16x16 stays the default; 32x32 was not tried (it can only cost more).

## Milestones 5 and 6: fixed icon slots that follow the game (0.43.0)

User chose (19 Dec) to build both. In stand-in mode (16x16, the default) a level gets K icon
slots, K = min(setting "Custom icon slots a level" (default 24), weapons with icons, what fits in
the HUD pool). Slot s has key 61600 + s and its own 16x16 texture; all share the one palette.

- Milestone 5: the batch puts in K empty (see-through) slots instead of one texture per weapon.
  Memory is capped by K, not by how many weapons are installed: 1 KB + 256 B a slot, plus the
  table copy and 24 B a slot of table entries.
- Milestone 6: every tick (in play and in menus) the framework gives the slots to the most
  wanted weapons: quick select slots, the weapon in hand, the vendor's shown entries
  (cursor-5..+6), owned weapons (the order page 2 lists them), then the rest. A weapon keeps its
  slot while it stays wanted. Changing a slot rewrites its 256 texels and tells the quick select,
  HUD row and menus the new key; a weapon without a slot shows its look's icon. Because the game
  uploads these textures again every frame (SetupGifPaging clears their VRAM places), the new
  picture shows at the next frame, and the port swaps in the sharp picture by its colours.
  Weapons granted mid-level now get their icon at once.

Test: set the slots to 2 with three owned weapons (all in quick select or not) and watch the
`icon slot` lines and the icons on the wheel, HUD, page 2 and vendor; then 24 (all keep a slot).

### Milestones 5-6 run 1 (19 Dec, 0.43.0, slots 2)

- Level 9: 2 slots, one block of 5464 bytes, HUD pool 11296 -> 5824.
- Slots follow quick select: putting the Blaster in a quick select slot from the editor gave it
  the Lobber's slot (`icon slot 1: handle 2 leaves it`, `handle 3 (key 61601)`); the ring and the
  wheel showed the right icons, and the Lobber its look's icon.
- Bug: the Quick Select editor's page 2 grid is drawn by the framework's overlay, which made its
  pictures from the icon tables and could only read 32x32 pictures, so every weapon with a slot
  was empty there. 0.43.1: the overlay takes a custom weapon's picture from the framework's own
  128x128 copy (cached per weapon, since slot keys change hands).

### Milestones 5-6 run 2 (19 Dec, 0.43.1, slots 2)

- Overlay fix works: `icon of handle 1/2/3 made into overlay picture` for all three weapons,
  so the editor's page 2 no longer depends on which weapon holds a slot.
- Swaps both ways: picking the Blaster took slot 1 from the Lobber; moving the Lobber into
  quick select slot 4 in the editor gave it back. Wheel use and switching fine. No errors.
- Still to check: slots 24 (all keep a slot), and a weapon granted mid-level.

### Milestones 5-6 run 3 (19 Dec, 0.43.1, slots 24): PASS

- Level 9: 3 of 3 slots, one block of 5740 bytes, HUD pool 11296 -> 5552 (same cost as
  milestone 4 with 3 weapons, as expected: K = 3).
- Editor page 2, the ring and the wheel show all three custom icons (user's screenshots).
  The Blaster's icon looks blocky because its source pixels are only 32x32 (RACRL's own icon);
  the two test weapons come from 64x64 pictures.
- Mid-level grant PASS (user, 19 Dec): weapons taken away lost their icons; given back, the icons returned at once.

Milestones 1-6 are done on NTSC-U. Limits: NTSC-U only; 8x8 stand-ins do not work; at most
24 slots a level (and fewer if the HUD pool is short); a weapon without a slot shows its look's
icon.
