# Changelog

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
