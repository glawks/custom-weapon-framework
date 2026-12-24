# 22. Each weapon's own picture on the Weapons screen

User (18 Dec): the base game shows a picture of each weapon (top right of the Weapons screen); mods
should give their own. Test pictures from the user (the Blaster's lives in blaster-example only, game-derived art stays out of this repo):
`test-rifle.png`, `test-lobber.png`.

## What the game does (decomp, NTSC v1.01)

- `UpdateItemGridMenu` sets `g_selected_item_material` (0x1ADB10) to the cursor item's row +0x06.
  So every custom weapon shows its look's picture (row 33 is a copy of the look's row).
- The picture comes from disc through a `MenuStream` (`UpdateMenuPreviewTexture`, func_002D9DA0):
  +0x30 entries {sector, count}, +0x34 flags (1: the index is +0x58 `fixed`), +0x44 state (0/2
  idle, 1/3 reading), +0x48 buffer, +0x50 the index loaded. When a read ends it uploads the buffer's
  8-bit picture {+8 width, +0xC height, +0x20 a 256-colour RGBA palette, +0x420 pixels} with
  `register_8bit_texture` (func_00294D80) into `g_map_overlay_state` (0x1C4FA0) +0x24C (CLUT
  block) and +0x250 (image block); its TEX0 is kept at +0x268.
- The Weapons screen's stream is thought to be D_00259C78 (its +0x44/+0x50 are compared with the
  material by the page's input handler). The port already swaps these uploads for sharper pictures
  from texture packs ("the upload at block 0x3324 drawn from a sharper picture (1536x768)").

## Plan (after the probe)

1. Probe (0.38.0, setting `picture_probe`, read only): log the candidate streams and the overlay
   state on change, and save each picture it sees as a .ppm (size and palette confirmed by eye).
2. Build: `orw_weapon_desc` gets `menu_picture` (a PNG in the weapon mod's folder). The framework
   makes an 8-bit copy at the game's size (256 colours) and, while that weapon is under the
   cursor on page 2 and the stream has the look's picture loaded, writes it into the buffer and
   uploads it again with `register_8bit_texture` to the same blocks. The full-size PNG is given
   to the port with `sharp_cells` (SDK 1.36), keyed by the 8-bit copy's colours, so it shows sharp.
3. Risks: the stock picture may show for the frames the read takes; the buffer may be reused
   between screens; `register_8bit_texture` from a mod tick must run where the game's own does
   (pause frame). The probe answers the first two.

## Probe result (0.38.0, 18 Dec)

- The Weapons screen's stream is **D_00259E70** (flags 0x21: index = +0x58 fixed = material, 0x20
  packed). D_00259C78 and D_0025E2B8 stayed idle. g_map_overlay_state was not used.
- It is UpdateMenuResourceStream (func_002DA328), double-buffered: 1/3/5 read and unpack, 6 -> 2;
  state 2 shows buffer 0 (index +0x50), state 4 buffer 1 (+0x54); a new index is read into the
  other buffer. Buffers 0x538000-ish, pictures 'PIF2' 256 x 256, format 0x13 (8-bit).

## Built: 0.39.0

- `orw_weapon_desc.menu_picture` (since 0.39.0, size-gated): a PNG, relative to the mod's own
  folder. weapon_picture.hpp fits it into a 3:2 frame (see-through around), makes 1024 x 1024 RGB
  (sharp) and 256 x 256 with a 256-colour median-cut palette (alpha 0..0x80) at registration (stb_image,
  MIT/public domain, third_party/stb).
- At registration close the framework gives the port one sharp page per picture (sharp_cells,
  256 x 256, scale 4, keyed by the painted colours).
- menu_pages tick_picture: on native page 2 with the cursor on a weapon with a picture, once the
  shown buffer holds the wanted index (state 2/4), it writes the palette (CSM1 order) at +0x20 and
  pixels at +0x420. Leaving (no picture, other cell, page 1, screen) sets that buffer's index to -1
  so the game reads its own picture again.
- Test weapons use assets/pictures/test-rifle.png and test-lobber.png (shipped in the package);
  blaster-example 0.5.0 passes assets/blaster.png.
- Risk: whether the game uploads the buffer every frame (else the painted picture shows only after
  the next upload). The log says "picture of N painted into buffer B".

## 0.39.0 run (18 Dec) and 0.39.1

- PASS: the Blaster's and test weapons' pictures show natively on page 2.
- But they covered the frame's cut corners, which the stock pictures don't. Guess: the stock
  pictures are see-through there (palette alpha) and the frame is drawn under them. 0.39.1 keeps
  every texel the stock picture has see-through (alpha < 0x20) see-through in ours (palette index
  255 is reserved for it; pictures now use 255 colours) and keys the port's sharper picture by the
  masked colours (one page per weapon and mask, sent before painting). The log says how many
  texels were kept see-through: 0 would mean the guess is wrong.
- 0.39.1 run: the mask is right (6841 see-through texels in the stock picture), but after painting
  the Blaster (letterboxed, see-through sides) the next weapon took the Blaster's mask (22460),
  because the mask was read from a buffer that already held our picture. 0.39.2 reads the mask only
  from a buffer still holding the game's picture and keeps it per stock picture index.
- 0.39.2 PASSED (user, 18 Dec): own pictures with the frame's corners, in any order. 0.39.3 turns the picture probe off by default.
- 0.40.0: setting test_lobber_planet (default 7, Siberius) gives the Test Lobber a vendor_planet to test the gate (user has visited Oozla, Maktar, Barlow, Notak). PASSED 19 Dec: the Lobber is only sold once Siberius is visited.
- 0.63.1 (24 Dec, user's log): the game's 128-ish placeholder ("If only we had all the art we need")
  tiled 2 by 2, no name, "Uses no ammo" on page 2: row 33 was the disc's own, as 33 was in hand with
  nothing bound (save loaded with a custom weapon in hand, paused before the restore), and
  `bind_for_menu` refused that state. It now fills the row for the page and puts it back after.
