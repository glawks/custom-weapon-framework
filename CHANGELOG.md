# Changelog

## 0.70.0 (not released)

- A weapon mod can give its weapon XP without a kill, with `add_xp`. The weapon levels up as from a kill,
  in hand or not. Existing mods don't have to change.

## 0.69.1 (2 Jan 2027)

- The Gadgetron vendor on Barlow sells only the custom weapons that ask for it. Before, every custom
  weapon with a price was sold there too. A weapon mod chooses with `vendor`: `ORW_VENDOR_GADGETRON` for
  only there, like the game's RaC1 weapons, or `ORW_VENDOR_BOTH`. Without it, the normal vendors sell the
  weapon. Ammo is sold at every vendor.
- Fixed: a RaC1 weapon that the Gadgetron vendor gives for free (a RaC1 save on the memory card) got its
  price back after a look at another page.
- Developer mode: the Test Rifle is sold only at the Gadgetron vendor, the Test Lobber only at the others.

## 0.68.1 (not released)

- Fixed: with every one of the game's weapons owned and a custom weapon in hand, the Weapons screen
  highlighted all custom weapons instead of the one in hand. There since the game draws these pages
  (0.36.0).

## 0.68.0 (25 Dec 2026)

The first public release since 0.58.0; it includes everything from 0.59.0 on.

- Weapon mods can group their weapons by page. Weapons that give the same `page_group`, such as "RaC3",
  share pages on the Weapons screen, in the Quick Select editor and at the vendor, whichever mods they
  come from, and the page line names the group ("Page 2/3: RaC3"). Weapons without a group
  have pages of their own after the groups'. No existing mod has to change.
- `menu_page` also gives the shown page's group, and still takes the shorter struct of older mods.
- Developer mode: **Extra test weapons have page groups** puts the extra test weapons in two groups.

## 0.67.0 (not released)

- Sharper custom weapon icons. Their outline is kept at 32 by 32 in game memory, as the game's own are
  (16 by 16 before), and OpenRAC gets a 256 by 256 picture to draw them from (128 by 128 before). This
  takes 46,336 bytes of OpenRAC's 380 KB for mods (21,760 before). An icon is still only as detailed as
  the picture its mod gives.
- Developer mode: **Custom icon size** tries 16, 32 or 64. See docs/30.

## 0.66.2 (not released)

- A weapon with a `vendor_planet` is sold once you have been on that planet or on any later one of the
  story. Before, only that planet counted, so a save that had skipped it never offered the weapon.

## 0.66.1 (not released)

- A custom weapon bought at the vendor goes in hand when you leave, as the game's own do. When another
  custom weapon was already in use, that one stayed in hand.

## 0.66.0 (not released)

- The vendor has pages. The first is the game's own list, as it is without the framework; custom
  weapons and their ammo start on the second, 64 entries a page, with as many pages as they need.
  L2/R2 (or the page keys) turn them, and "Page 1/2" shows at the top when there is more than one.
  Before, custom weapons were added to the game's list, which holds 64 entries in all.
- Developer mode: **Extra test weapons are for sale** puts the extra test weapons up for sale at the
  vendor instead of giving them, to try its pages.

## 0.65.0 (not released)

- The Weapons screen and the Quick Select editor have as many pages as the owned custom weapons need,
  24 a page: up to 24 weapons give one page after the game's own, up to 48 two, and so on. L2/R2 (or
  the page keys) turn them one at a time. Before, weapons past the 24th could not be reached there.
- 32 icon slots, so a full page and the 8 quick select slots all show their own icons in the editor.
- With more than 12 weapon pictures looked at, or more than 40 weapons with icons, pictures and icons
  stay sharp: the framework gives OpenRAC those in use instead of running into its limit.
- Developer mode: **Extra test weapons** adds up to 72 numbered weapons to try the pages with.

## 0.64.0 (not released)

- Custom weapon icons are kept in the memory OpenRAC now sets aside for mods (`guest_block`), so all
  24 icon slots are there on every level, Endako too, and the level's own HUD memory is left alone.
  On an OpenRAC without it, icons work as before.
- With more than 24 custom weapons, the ones on the page being shown get their icons first.
- Built with SDK 1.42.6, fetched with git: OpenRAC no longer publishes SDK zips.

## 0.63.1 (not released)

- Fixed: page 2 showed the game's placeholder picture, no name and "Uses no ammo" for every custom
  weapon when a save was loaded with a custom weapon in hand and the game was paused before the
  framework had put it back. The weapons' own ammo was not affected. There since 0.52.7.

## 0.63.0 (not released)

- The game's menus write a custom weapon's level after its name ("Blaster V3"): the Weapons screen,
  the Quick Select editor and the wheel. Weapons with one level, and levels with a `level_name`, show
  the name alone. Setting **Weapon level in names**, on by default.
- For mods that draw the menus their own way (Native+): `level_info` gives a weapon's level, how many
  it has and its XP towards the next; `menu_page` gives the page shown, its page buttons and the
  weapon in each cell; `claim_page_label` lets such a mod draw the "Page 1/2" line in its own place.

## 0.62.0 (not released)

- Developer mode: with several weapon mods on, the Custom weapons tab can work on any of them. A new
  row, **Picked weapon**, chooses which one is put in hand, taken away or given XP. Before, only the
  first one registered could be.
- "Refill every weapon" fills all owned custom weapons, not only the test weapons and that first one.
- Each press of an "XP to the next level" row counts, also several while the menu is open. They were
  taken as one press.

## 0.61.2 (not released)

- The pickup message colours only the weapon's name, as the game's own do. The word "ammo" after it
  had the name's colour too.

## 0.61.1 (not released)

- The pickup message ("Got 1 ... ammo") changes its name as soon as the weapon reaches a level with a
  `level_name`. It kept the old name until the next level load or until another custom weapon's message.

## 0.61.0 (not released)

- A weapon can have a Weapons screen picture for each level: `level_menu_picture` in
  `orw_weapon_desc`. A level without one shows `menu_picture`.

## 0.60.0 (not released)

- A weapon can have another name at some of its levels: `level_name` in `orw_weapon_desc`. The HUD,
  wheel, Weapons screen, vendor, pickup messages and `describe` show the current level's.

## 0.59.0 (not released)

- A weapon can have a model for each level: `level_model_source` and `level_model_scale` in
  `orw_weapon_desc`. A level without one holds the weapon's own model.
- A weapon's models can be files of its own mod: set `model_source` (or `menu_model_source`) and
  leave `model_game` out. The mod may make the file itself before it registers.
- Mods built against an older `service.h` keep working as the description grows: what theirs lacks
  counts as 0. Before, the framework refused any description shorter than its own.
- Changing between weapons with models of their own no longer makes a new prop each time (OpenRAC
  has 256 for all mods until the next level load).

## 0.58.0 (20 Dec 2026)

- Kill XP goes to the custom weapon that hit the enemy, even if the player switched to another
  custom weapon before it died (bombs, minions, slow shots). Weapon mods post their hits with the
  new service call `post_hit_ex(weapon, hit)`, which takes the same hit as the port's `moby_hit`
  (any mask). `post_hit` works the same way and no longer needs the weapon in hand.
- A kill the framework can't trace (a hit posted with `moby_hit`) goes to the custom weapon that
  fired last, within 5 seconds, instead of the one in hand.

## 0.57.0 (20 Dec 2026)

First public release. Smoke-tested in game with Expanded Quick Select 2.1.1 and the Blaster
example 0.7.0 (vendor purchase, wheel, Weapons page 2, HUD, save and reload, Developer mode on
and off); every feature passed on NTSC-U v1.01, PAL and NTSC-U v2.00 in 0.52 to 0.56.

- Renamed from `openrac-weapons` to **Custom Weapon Framework**, mod id `custom-weapon-framework`.
  The service is now `custom-weapon-framework/registry` (`ORW_SERVICE_NAME`); the old name is kept
  in `service.h` as `ORW_SERVICE_NAME_OLD` for mods that also want to find older builds. Weapon mods
  must update `requires` to `custom-weapon-framework >=0.57.0`. Mod data saved under the old id is
  not carried over.
- New setting **Developer mode** (off by default, section Developer). Only when it is on: the two
  test weapons (Test Rifle, Test Lobber), the Custom weapons tab in OpenRAC's menu, the debug
  grant, and the developer settings (vendor preview size and turn, overlay HUD panel, hit log,
  disc address check).
- Removed the research probes (ammo, Item_Colors, picture) and settings that only served
  development: hide mode, native pages, icon stand-in size and slot count, page and wheel text
  nudges, wheel native text, test Lobber planet. Their tested values are now fixed.
- Release workflow: six-platform build and test, combined zip, `SHA256SUMS`,
  `tools/verify_release.py`, attested GitHub release from a `release: publish vX.Y.Z` commit.
- Licence: GPL-3.0-or-later (the service header stays MIT).

## Before 0.57.0

Developed as `openrac-weapons` 0.3 to 0.56. See [docs/README.md](docs/README.md) for each phase's
plan and test record: proxy id 33, own XP and levels, Quick Select and Weapons page 2, native
vendor, icons and pictures, PAL and v2.00 support, Expanded Quick Select integration, native HUD
weapon box and crate ammo.
