# 32. Custom weapons at the Gadgetron vendor (0.69.0)

Status: built and unit tested. 0.69.0 was tried on NTSC-U (2 Jan 2027): the Gadgetron flag is read right, but
every custom weapon that did not set `vendor` was sold there too. 0.69.1 makes Gadgetron opt-in; the
user reported it "works in game now" the same day, without noting the disc or the steps.

Asked for by a weapon modder on 2 Jan 2027: sell a custom weapon at Barlow's Gadgetron vendor like the
game's own RaC1 weapons. Decided by the user: the weapon's mod chooses, and ammo is sold everywhere.

## How the game tells the vendors apart

From rac2-decomp (`open_vendor_menu.c`, `shop_build_vendor_weapon_list.c`, `structs/vendor.h`):

- The Gadgetron vendor is the weapon vendor (mode 0, +0x50) with `is_gadgetron` (+0x744) set to 1.
  `OpenVendorMenu` clears the state, sets the flag from the vendor's moby (+0x94 of its pvars is 3) and
  then builds the list, so the flag is right when our `Vendor_BuildList` hook runs. Nothing changes it
  while the shop is open.
- The NTSC-U v1.01, PAL and v2.00 sources set it the same way and share one struct, so the offset is the
  same on all three. Read in a running game on NTSC-U only.
- There, the game lists the Bomb Glove, Tesla Claw, Visibomb, Decoy Glove, Walloper and RYNO II: the
  weapon until it is owned, then its ammo.

## What the framework does

- `orw_weapon_desc.vendor`, at the end of the struct: `ORW_VENDOR_MEGACORP` (0, the normal vendors only),
  `ORW_VENDOR_GADGETRON` (only there) or `ORW_VENDOR_BOTH`. Mods built against an older `service.h` have 0,
  so Gadgetron no longer sells their weapons.
- Ammo of owned weapons is listed at every vendor. `vendor_planet` and `price` count as before.
- Custom weapons start on page 2 there too; with none for sale and no ammo there is no page 2.

## RaC1 weapons for free

With a RaC1 save on a memory card the Gadgetron vendor gives RaC1 weapons for free. It marks them in the
entries (+0x10) when it has read the card, which is after the list was built. Since 0.66.0, going to page
2 and back wrote the list as first built, and the mark was lost; now it is kept. If the card is read
while another page is up, the mark is still missed until the vendor is opened again.

## To check in the game

1. Developer mode on, the Test Rifle and Test Lobber not owned (Custom weapons tab, take them away).
2. At Barlow's Gadgetron vendor, page 2 has the Test Rifle and no other weapon for sale (the ammo of
   custom weapons you own is there too). Buy it.
3. At a normal vendor, page 2 has the Rifle's ammo, the Test Lobber (once Siberius is visited) and the
   other mods' weapons.

Useful log line: at the Gadgetron vendor it starts `Gadgetron vendor: N of the game's entries`.
