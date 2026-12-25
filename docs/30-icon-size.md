# 30. Icon size (0.67.0)

Why custom icons looked blurry, what larger ones cost, and how to try them.

## Where the size comes from

An icon passes through two limits:

1. **The weapon mod's own picture** (`icon_picture`). The RAC3 weapons mod gives 32 by 32 pictures
   (seen in a user's log, 24 Dec 2026). The framework takes any size.
2. **The framework's stand-in**, the texture in game memory. OpenRAC draws the icon's colours from our
   sharp picture, but takes its opacity, so its outline, from the stand-in, enlarged smoothly. It was
   16 by 16, half of what even a 32 by 32 picture has.

Since 0.67.0 the stand-in is 32 by 32, the size of the game's own icons, and the sharp picture is 256 by
256 (128 before). Enlarging adds no detail: a 32 by 32 picture still has 32 by 32 pixels of colour.

## What it costs

Of the 389,120 bytes OpenRAC sets aside for all mods, with 32 slots (256 header, 1,024 palette,
side x side x 32 textures, 12,288 icon tables):

| Stand-in | Bytes | Share |
| --- | --- | --- |
| 16 by 16 | 21,760 | 6% |
| 32 by 32 (default) | 46,336 | 12% |
| 64 by 64 | 144,640 | 37% |
| 128 by 128 | 537,856 | does not fit |

The sharp pictures are in the PC's memory, 192 KB an icon, and take none of this.

The game also uploads every icon on screen each frame. 32 by 32 is what its own icons take; 64 by 64 is
four times that, and is not proven in the game.

Without `guest_block`, or when it has no room for the size, the framework uses 16 by 16.

## To check in the game

1. Start with the default. The log says `stand-ins 32x32`. Look at the wheel, HUD, Weapons pages, editor
   and vendor, on a page full of custom weapons.
2. Developer mode, **Custom icon size**: 64 by 64, then restart. Look for missing or garbled icons.
3. For detail past 32 by 32, the weapon's `icon.png` has to be larger: 128 or 256 square.

## Checked before

The slots and pages of docs/28 passed on NTSC-U on 24 Dec 2026 (0.66.0, 77 weapons).
