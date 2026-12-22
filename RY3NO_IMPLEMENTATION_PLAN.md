# RY3NO implementation plan and technical summary

For review. No implementation has started. Evidence is in `WEAPON_FRAMEWORK_ARCHITECTURE.md`,
`RY3NO_BACKPORT_ANALYSIS.md` and `RY3NO_COMPATIBILITY_ASSESSMENT.md`.

## 1. Technical summary

**How much of the framework is reusable?** Nearly all of it, unchanged: registration, ammo, XP, five levels,
saves, input, kill credit, vendor, HUD, menus and crate ammo. It has nothing for missiles, targeting or
effects, which is by design.

**What new functionality is required?** In the weapon: targeting with claims, simulated missiles, area damage,
effects and sound, and the RYNOCIRATOR strike. In the framework: three small changes (F1 to F3), and
possibly a per-level model (F4).

**How difficult is it?** Registration, ammo, upgrades and vendor: easy. Missiles, targeting and damage:
moderate, with a working pattern in blaster-example. Faithful effects and support on all three discs: hard.

**Biggest risks**
1. Speed: 16 or more missiles at once, each with a collision query and props. Unmeasured.
2. Game function addresses on PAL and NTSC-U v2.00. The existing pattern is NTSC-U v1.01 only.
3. RAC3's damage, fire rate and XP values are not in the source, and RAC2 needs its own balance.
4. The look of explosions and trails, with RAC2's limited effect calls.
5. Missiles following a reused moby slot after their target dies.

**Can RYNOCIRATOR be an upgrade of the same weapon?** Yes. RAC3 does exactly that (level 5 of item 151), and
the framework supports up to 8 levels. Only its displayed name needs a framework change.

**What first?** Stage 0: read the real values and settle the unknowns in game, before writing weapon code.

**Which framework improvements help future backports?** F1 (older mods keep working), F2 (RAC3 data access)
and F3 (names per level).

**Which RAC3 commit was investigated?** `47fb84943843a1c4fea0b561e1eefd39821703c0`, OpenRAC's current pin.

**How are the two RAC3 decomp locations related?** `git.openrac.dev/OpenRAC/rac3-decomp` is the main repository, where changes are
made, and `github.com/OpenRAC/rac3-decomp` describes itself as its read-only mirror. Checked on 2026-12-22:
both `master` branches are at `9b14e72dee944e3d9572b195343f296e87c4a5e9`, with the same 1434 commits. The main
repository also has work branches that the mirror lacks. OpenRAC pins a commit 2 behind that head, and the
RY3NO source files are identical in both.

**Is `rac3-backport` correctly set up and isolated?** Yes. It was created from `main` at
`71d939c126fbfd9467f6188f97e8d5ae287d2f3a`. No `rac3-backport` existed before and the repository has no `dev`
branch. It adds only these four documents. No existing file was changed.

## 2. Where the weapon should live

Recommended: `weapons/ry3no/` on `rac3-backport`, built as its **own mod package** that reaches the framework
only through the service. It keeps the framework and weapon apart and all work on the one branch. The
framework's convention is that weapons live in their own repositories, so it can be moved out later without
code changes.

```
weapons/ry3no/
  openrac-mod.json
  src/ry3no_mod.cpp      service, trigger, tick
  src/ry3no_stats.hpp    per-level values
  src/targeting.*        selection and claims     (no game calls, host-tested)
  src/missiles.*         movement, life, splash   (no game calls, host-tested)
  src/game_rac2.*        CollLine, moby reads, per-disc addresses
  src/effects.*          props, overlay, sounds
  src/rynocirator.*      gather and strike
  tests/
```

## 3. Stages

The order differs from the suggested one in two places. A data and probe stage comes first, because later
choices depend on it. Collision and damage come **before** homing, so that each later stage can be tested
against real enemies.

Every stage ends with a build, the host tests, a report of branch and commit, and your in-game check. A
feature is only called working after that check.

| Stage | Work | May modify | Done when |
|---|---|---|---|
| **0. Data and probes** | Read RAC3 row 151 values from your prepared data. Find the RY3NO models. Verify `CollLine` on each disc. Time 16 to 48 test missiles | `weapons/ry3no/probe/` only | values and answers written into the docs |
| **1. Registration** | F1 and F2 in the framework, then the mod package, five levels, ammo caps | `src/mod/main.cpp`, `service.h`, `openrac-mod.json`, tests, docs; `weapons/ry3no/` | weapon can be given, held, saved, reloaded |
| **2. Firing and ammo** | Trigger, rate per level, 1 ammo per volley, dry fire | `ry3no_mod.cpp`, `ry3no_stats.hpp` | counts correct at 50 and 60 Hz |
| **3. Missiles** | Volley of 8 or 16, flight, corkscrew, delay, life, simple prop | `missiles.*`, `effects.*` | host tests pass; missiles seen in game |
| **4. Collision and damage** | Line hits, direct damage, splash, kill credit | `game_rac2.*`, `missiles.*` | enemies and walls hit; XP goes to RY3NO |
| **5. Targeting and homing** | Cone, sight check, claims, 5-unit pull, markers | `targeting.*`, `missiles.*` | volleys spread over several enemies |
| **6. XP and upgrades** | Thresholds, V1 to V4 differences, balance | `ry3no_stats.hpp` | V1 to V4 reached by play |
| **7. RYNOCIRATOR** | F3, then rally point, spiral, strike, flash | framework name field; `rynocirator.*` | V5 shows its name and attack |
| **8. Visuals and audio** | Gun model, trails, explosions, sounds; F4 if needed | `effects.*`, assets | your approval of the look |
| **9. Vendor and HUD** | Price, planet, icon, picture, preview, crate ammo | descriptor, assets | bought and refilled in game |
| **10. Compatibility** | Three discs, blaster-example alongside, saves without the mod, long session | fixes only | full checklist passed |

Stages run one after another, since most of them touch `ry3no_mod.cpp` or `missiles.*`. Stages 8 and 9 could
overlap if their files are kept apart.

## 4. Framework rules during the work

- The framework gets only F1 to F4, each in its own commit with a host test.
- No RY3NO name, id or value enters `src/core` or `src/backend`.
- Shared-looking missile and targeting code stays in the weapon until a second weapon needs it.

## 5. Choices for you at review

1. **Location:** `weapons/ry3no/` in this repository (recommended) or a new repository.
2. **Missiles:** simulated by the mod (recommended) or RAC2's own RYNO II rockets.
3. **Balance:** tuned to feel right in RAC2 (recommended), or RAC3's raw numbers.
4. **Assets:** model and icon read from the player's own RAC3 data at run time (recommended), so no game
   asset is shipped. Players would need RAC3 prepared in OpenRAC.

## 6. Open questions

- RAC3 row 151 values: damage, splash, rate, shot speed, XP steps, prices.
- Which model classes V1 to V5 use. OpenRAC's extractor lists held classes 6257 (0x1871) and 7649 (0x1DE1), so
  the gun models should be in prepared RAC3 data. The missile classes (0x1873, 0x1DCE) are not in that list.
- Whether the Lancer's hand pose suits the RY3NO.
- Whether the normal hit kind breaks crates and other breakables.
- A route for RAC3's own sounds that ships no game asset was not found. RAC2 sounds are the fallback.
