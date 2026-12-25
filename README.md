# Custom Weapon Framework (Ratchet & Clank: Going Commando)

An [OpenRAC](https://github.com/OpenRAC/OpenRAC) mod that lets other mods add their own weapons
to Going Commando. Mod id: `custom-weapon-framework`.

On its own it adds no weapons: install it together with a weapon mod, such as the
[Blaster example](https://github.com/glawks/blaster-example).

Discs: NTSC-U v1.01 (`ntsc`), PAL (`pal`), NTSC-U v2.00 (`ntsc2`). Everything up to 0.58.0 is
tested in game on all three, on Windows; for what is new since then, tests on PAL and v2.00 are not
recorded yet. The other platform packages are built but not gameplay-tested.

## What a custom weapon gets

- Its own ammo, XP and upgrade levels, saved per save slot (the game's save is not changed).
- Kill XP goes to the custom weapon, not to the stock weapon whose look it borrows.
- A place in Quick Select, and as many pages as the owned custom weapons need, 24 a page (L2/R2, or
  C/V on a keyboard), on the Weapons screen and in the Quick Select editor, drawn by the game with the weapon's own icon, name, ammo, XP bar and
  picture.
- The game's HUD weapon box shows it in hand.
- Weapon mods can share a named page there and at the vendor ("RaC3", say), even between authors.
- Sold at the vendor (with its ammo once owned), on pages after the game's own list (L2/R2, or the
  page keys), from a planet the weapon mod chooses.
- Ammo from crates, with about the same odds as each stock weapon, and a pickup message with its
  name.
- Works with [Expanded Quick Select](https://github.com/glawks/expanded-quick-select) 2.1.1+
  (optional): custom weapons also fill its extra wheels. Neither mod needs the other.

## Settings

| Setting | Default | What it does |
|---|---|---|
| Custom weapons in the game's HUD | on | The game's weapon box shows a custom weapon in hand. |
| Custom weapons in quick select | on | A custom weapon put in hand from a menu takes the first empty quick select slot. |
| Sell custom weapons and their ammo at vendors | on | Priced custom weapons, and their ammo, on the vendor's pages after the first. |
| Custom weapon ammo from crates | on | Crates can drop ammo for every owned custom weapon. |
| Previous page key, Next page key (C, V) | | Keyboard/mouse: turns the pages of the Weapons grid and the vendor. |
| **Developer** section | | |
| Developer mode | off | For weapon mod authors: two test weapons (Test Rifle, Test Lobber), a Custom weapons tab in OpenRAC's menu (pick any mod's weapon, put in hand, take away, refill, XP), and the settings below. |
| Extra test weapons | 0 | Up to 72 numbered weapons, all owned, to try several weapon pages. |
| Extra test weapons are for sale | off | Those weapons are sold at the vendor instead, to try its pages. |
| Extra test weapons have page groups | off | Those weapons are split over Group A, Group B and none, to try shared pages. |
| Vendor preview size, turn X/Y/Z | | Live tuning of a weapon's vendor preview model, to find its `menu_model_*` values. |
| Overlay HUD panel, Log the game's hits, Disc address check | off | Extra panel, log of the game's hits, read-only address check per disc. |

## Making a weapon

See [docs/MODDING-GUIDE.md](docs/MODDING-GUIDE.md). Weapon mods talk to the framework only through
the service `custom-weapon-framework/registry`, declared in
[include/openrac-weapons/service.h](include/openrac-weapons/service.h) (MIT, so any mod can copy
it). Add to your manifest:

```json
"requires": [{ "id": "custom-weapon-framework", "version": ">=0.57.0" }]
```

## Build

One step: `build.cmd` on Windows, `./build.sh` on Linux or macOS. It fetches the pinned SDK
(`sdk.lock`, pinned by its commit; needs git), builds, runs the tests and leaves the installable zip in `dist/`.
By hand:

```sh
python3 tools/fetch_sdk.py
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build
python3 .sdk/openrac-mod-sdk-1.42.6/tools/package_mod.py build/package/orw_weapons -o dist
```

Install the zip from `dist/` in the OpenRAC launcher's Mods tab.

## Releases

[.github/workflows/build-and-release.yml](.github/workflows/build-and-release.yml) builds and tests
six platforms (Windows, Linux x86_64/arm64, macOS arm64/x86_64, Android arm64) on every push and
pull request, merges them into one zip and checks it with
[tools/verify_release.py](tools/verify_release.py). A commit on the default branch whose subject is
`release: publish vX.Y.Z` (matching the manifest version) creates the tag and publishes an attested
GitHub release with `SHA256SUMS`. Changes: [CHANGELOG.md](CHANGELOG.md).

## Layout

| Path | What |
|---|---|
| `openrac-mod.json`, `assets/` | the manifest and packaged files, at the top as the launcher expects |
| `src/core/` | the engine-free registry and the backend interface |
| `src/backend/rac2/` | the proxy backend; `discs.hpp` holds every per-disc address |
| `src/mod/` | the mod: menus, vendor, icons, HUD, crate ammo, test weapons |
| `include/openrac-weapons/service.h` | the service weapon mods use |
| `tests/` | host unit tests |
| `docs/` | design notes, research and test records ([index](docs/README.md)) |

The borrowed-id probe and source scans used to clear item id 33 are in
[glawks/custom-weapon-tools](https://github.com/glawks/custom-weapon-tools).

## History

The framework was developed as `openrac-weapons` (0.3 to 0.56); 0.57.0 renamed it. Its mod data is
kept under the mod id, so data saved by `openrac-weapons` is not read by `custom-weapon-framework`.
The phase plans and test records in [docs/](docs/README.md) still use the old name.

## Licences

GPL-3.0-or-later (see [LICENSE](LICENSE)) since 20 Dec 2026; copies taken before then keep the MIT
licence they came with. The service header `include/openrac-weapons/service.h` stays MIT.
