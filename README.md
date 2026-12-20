# OpenRAC custom weapon framework: standalone prototype (Ratchet & Clank: Going Commando)

A prototype of a future OpenRAC SDK feature: custom weapons with their own identity, registered
by mods, that the engine runs by borrowing a native item id only while it has to see them. It is
built as an independent native mod on the released OpenRAC mod SDK (1.42.4) and does not change
the SDK, the port or Expanded Quick Select.

Target discs: NTSC-U v1.01 (`ntsc`), PAL (`pal`), NTSC-U v2.00 (`ntsc2`).

## Status

| Phase | State | Where |
|---|---|---|
| 0. SDK, engine and environment | done | [docs/00-environment.md](docs/00-environment.md) |
| 1. Borrowed id safety | **done on all three discs** (1, 11, 33, 35, 40 cleared on NTSC-U v1.01, PAL, NTSC-U v2.00) | [docs/04-probe-results.md](docs/04-probe-results.md), [docs/01-borrowed-id-safety.md](docs/01-borrowed-id-safety.md), [id-probe in custom-weapon-tools](https://github.com/glawks/custom-weapon-tools/tree/main/probes/id-probe) |
| 2. Core registry | done: engine-free, 208 unit checks | [docs/03-phase2-registry.md](docs/03-phase2-registry.md), [src/core](src/core) |
| 3. Proxy (one borrowed id, 33) | **done on all three discs** (0.3.4): full in-game test on NTSC-U, smoke tests on PAL and v2.00, 118 host checks | [docs/05-phase3-plan.md](docs/05-phase3-plan.md), [docs/06-phase3-testing.md](docs/06-phase3-testing.md), [src/mod](src/mod) |
| 4, 5. Dummy weapons, test UI | Phase 4 built (0.4.0): own XP and levels per weapon saved in the mod, shot tracking, menu ammo, overlay HUD; **done on all three discs** (0.4.2): full in-game test on NTSC-U, smoke tests on PAL and v2.00 | [docs/07-phase4-plan.md](docs/07-phase4-plan.md), [docs/08-phase4-testing.md](docs/08-phase4-testing.md) |
| 4b. Own model (prop presentation) | done on NTSC-U (0.5.4): Test Blaster holds the RaC1 Blaster model copied from your RaC1 data, hides the Lancer, earns its own XP | [docs/10-phase4b-plan.md](docs/10-phase4b-plan.md), [docs/11-phase4b-testing.md](docs/11-phase4b-testing.md) |
| 4c. Own fire (RaC1 Blaster mod) | built (openrac-weapons 0.7.0 + rac1-blaster 0.1.0): the framework's service for other mods, custom fire, and a separate GPL Blaster mod with its own bolts, auto-aim and hits; in-game test next | [docs/12-phase4c-plan.md](docs/12-phase4c-plan.md), [docs/14-phase4c-testing.md](docs/14-phase4c-testing.md) |
| 4c-b. RACRL's Blaster on the framework | PASS on NTSC-U (racrl-blaster 0.1.2, Windows): RACRL's Blaster Dev 0.5.5 ported as given, with the item, menus, ammo, XP and save moved to the framework; replaces our own rac1-blaster in the packages; fires, draws and gets XP in game | [docs/15-racrl-port-plan.md](docs/15-racrl-port-plan.md), [docs/16-racrl-port-testing.md](docs/16-racrl-port-testing.md) |
| 6. EQS integration | **done on all three discs** (framework 0.53.x + EQS 2.1.0, released): custom weapons on EQS's extra wheels | [docs/25-eqs-integration.md](docs/25-eqs-integration.md) |
| Native HUD weapon box | **done on all three discs** (0.54.2) | [docs/26-native-hud.md](docs/26-native-hud.md) |
| Ammo from crates | **done on all three discs** (0.56.1): drops for every owned custom weapon, named pickup message, `pickup_ammo` | [docs/27-ammo-drops-plan.md](docs/27-ammo-drops-plan.md) |
| 7. SDK extraction | not started | |

Phase 1's result: ids 0, 6, 15, 34, 47, 48 and 52 are used by the game. Ids 1, 11, 33, 35 and 40
have no use in the code of any release, and need the probe's runtime check before any is used.

## Layout

| Path | What |
|---|---|
| `src/core/` | the engine-free registry (no SDK or game headers) and the backend interface |
| `tests/` | host unit tests (`ctest --test-dir build`) |
| `src/backend/rac2/discs.hpp` | every version-specific address the prototype uses, per disc |
| `src/backend/rac2/` | the proxy backend (engine-free logic over `Engine`) and `SdkEngine`, its game side |
| `openrac-mod.json`, `assets/` | the mod's manifest and its packaged files, at the top as the OpenRAC launcher expects |
| `src/mod/` | the mod: registry + backend, two test weapons, menus, vendor, icons, HUD, crate ammo |
| `include/openrac-weapons/service.h` | the service other mods use |

The borrowed-id probe (stage 1) and the Phase 1 source scans moved to
[glawks/custom-weapon-tools](https://github.com/glawks/custom-weapon-tools) on 20 Dec 2026, so this repository builds the framework mod only.
| `docs/` | every finding, proposal and research write-up as Markdown ([index](docs/README.md)) |

## Build

One step: `build.cmd` on Windows, `./build.sh` on Linux or macOS. It fetches the pinned SDK, builds,
runs the tests and leaves the installable zip in `dist/`. By hand:

```sh
python3 tools/fetch_sdk.py                 # the SDK sdk.lock pins, into .sdk/ (SHA-256 checked)
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build                     # the registry's unit tests
python3 .sdk/openrac-mod-sdk-1.42.4/tools/package_mod.py build/package/orw_weapons -o dist
```

Install the zip from `dist/` in the OpenRAC launcher's Mods tab.

## Re-running the source scans

The scans are in [glawks/custom-weapon-tools](https://github.com/glawks/custom-weapon-tools) (`tools/id-scan`).

Mod authors: see [docs/MODDING-GUIDE.md](docs/MODDING-GUIDE.md) to make your own custom weapon.

## Licenses

GPL-3.0 (see [LICENSE](LICENSE)) since 20 Dec 2026; copies taken before then keep the MIT licence
they came with. The service header,
[include/openrac-weapons/service.h](include/openrac-weapons/service.h), stays MIT so that a weapon
mod under any licence can copy it. This repo holds only the framework: example weapons live in their
own repos and talk to openrac-weapons only through that service. The Blaster example (RACRL's
GPL-3.0 RaC1 Blaster on the framework) is [glawks/blaster-example](https://github.com/glawks/blaster-example);
it moved there from `mods/racrl-blaster` on 18 Dec 2026, and our earlier rewrite (`mods/rac1-blaster`,
GPL-3.0 because it followed the RaC1 decomp's Blaster) was removed. The phase docs below still name
those folders as they were then.
