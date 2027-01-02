# 32. Weapons sold only at the Gadgetron vendor (0.69.0)

Status: built and unit tested, not yet tried in the game.

Asked for by a weapon modder on 2 Jan 2027: sell a custom weapon at Barlow's Gadgetron vendor like the
game's own RaC1 weapons. Decided by the user: the weapon's mod chooses, and ammo is sold everywhere.

## How the game tells the vendors apart

From rac2-decomp (`open_vendor_menu.c`, `shop_build_vendor_weapon_list.c`, `structs/vendor.h`):

- The Gadgetron vendor is the weapon vendor (mode 0, +0x50) with `is_gadgetron` (+0x744) set to 1.
  `OpenVendorMenu` clears the state, sets the flag from the vendor's moby (+0x94 of its pvars is 3) and
  then builds the list, so the flag is right when our `Vendor_BuildList` hook runs. Nothing changes it
  while the shop is open.
- The NTSC-U v1.01, PAL and v2.00 sources set it the same way and share one struct, so the offset is the
  same on all three. It has not been read in a running game yet.
- There, the game lists the Bomb Glove, Tesla Claw, Visibomb, Decoy Glove, Walloper and RYNO II: the
  weapon until it is owned, then its ammo.

## What the framework does

- `orw_weapon_desc.vendor`, at the end of the struct: `ORW_VENDOR_ANY` (0, every vendor, as before) or
  `ORW_VENDOR_GADGETRON`. Mods built against an older `service.h` have 0.
- With `ORW_VENDOR_GADGETRON`, the weapon is listed only when the flag is set. Its ammo is listed at every
  vendor once it is owned. `vendor_planet` and `price` count as before.
- Custom weapons start on page 2 there too.

## RaC1 weapons for free

With a RaC1 save on a memory card the Gadgetron vendor gives RaC1 weapons for free. It marks them in the
entries (+0x10) when it has read the card, which is after the list was built. Since 0.66.0, going to page
2 and back wrote the list as first built, and the mark was lost; now it is kept. If the card is read
while another page is up, the mark is still missed until the vendor is opened again.

## To check in the game

1. Developer mode on, and the Test Rifle not owned (Custom weapons tab, take it away). At a normal vendor
   it is not for sale.
2. At Barlow's Gadgetron vendor, press R2: the Test Rifle is there for 5,000 bolts. Buy it.
3. At a normal vendor, its ammo is now on page 2.
4. A custom weapon without the setting is for sale at both.

Useful log line: at the Gadgetron vendor it starts `Gadgetron vendor: N of the game's entries`.
