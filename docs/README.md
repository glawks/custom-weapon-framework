# Documents

Everything researched or decided for the prototype, as Markdown. New findings are added here.

| File | What |
|---|---|
| [00-environment.md](00-environment.md) | Phase 0: SDK APIs, RaC2 hook points, the engine's weapon path, corrections to the earlier docs |
| [01-borrowed-id-safety.md](01-borrowed-id-safety.md) | Phase 1: safety report for the 12 candidate ids on all three discs, and the runtime checklist |
| [02-proposal-next-stages.md](02-proposal-next-stages.md) | Proposed approach and risks for phases 2 to 5 |
| [03-phase2-registry.md](03-phase2-registry.md) | Phase 2: the core registry as built |
- [04-probe-results.md](04-probe-results.md): runtime probe logs and what they show
- [05-phase3-plan.md](05-phase3-plan.md): Phase 3 plan, proxy id 33 on NTSC-U
- [06-phase3-testing.md](06-phase3-testing.md): what Phase 3 built and the in-game test steps
- [07-phase4-plan.md](07-phase4-plan.md): Phase 4 plan (own XP and levels per weapon, shot tracking, menu ammo, overlay HUD), approved and built
- [08-phase4-testing.md](08-phase4-testing.md): what 0.4.0 adds and the Phase 4 in-game test steps
- 18 Dec 2026: `mods/racrl-blaster` moved to [glawks/blaster-example](https://github.com/glawks/blaster-example) and `mods/rac1-blaster` was removed; docs 09-16 name them as they were.
- [09-racrl-blaster-review.md](09-racrl-blaster-review.md): read-only review of RACRL's RaC1 Blaster port (GPL; uses item 15) and what hosting it would need
- [10-phase4b-plan.md](10-phase4b-plan.md): Phase 4b plan, a custom weapon holding the RaC1 Blaster model (prop presentation), approved and built (0.5.0)
- [11-phase4b-testing.md](11-phase4b-testing.md): the Phase 4b test steps and runs (passes on NTSC-U at 0.5.4)
- [12-phase4c-plan.md](12-phase4c-plan.md): Phase 4c plan, the Blaster's own fire as a separate GPL mod through a framework service (approved 16 Dec 2026; step 1 built)
- [13-phase4c-probe-testing.md](13-phase4c-probe-testing.md): Phase 4c-1 hit probe (0.6.0): passed
- [14-phase4c-testing.md](14-phase4c-testing.md): Phase 4c, the RaC1 Blaster's own fire (openrac-weapons 0.7.0 + rac1-blaster 0.1.0) test steps
- [15-racrl-port-plan.md](15-racrl-port-plan.md): plan to port the RACRL Blaster as given onto the framework (approved)
- [16-racrl-port-testing.md](16-racrl-port-testing.md): test steps for racrl-blaster 0.1.0 on the framework
- [17-phase5-pages-plan.md](17-phase5-pages-plan.md): Phase 5 draft plan, custom weapon pages in quick select
- [18-phase5-menu-pages-plan.md](18-phase5-menu-pages-plan.md): Phase 5 Weapons screen and Quick Select editor page 2 (5a to 5c), wheel names
- [19-vendor-plan.md](19-vendor-plan.md): plan for buying custom weapons at the vendor, and the vendor probe
- [20-native-menus-investigation.md](20-native-menus-investigation.md): can the Weapons screen and quick select draw each custom weapon natively (investigation)
- [21-native-menus-plan.md](21-native-menus-plan.md): plan to draw custom weapons natively in the Weapons screen, editor and wheel
- [22-weapon-pictures.md](22-weapon-pictures.md): each weapon's own picture on the Weapons screen (probe 0.38.0)
- [23-icon-memory.md](23-icon-memory.md): custom weapon icons owned by the framework, HUD memory use (0.41.0)
- [24-release-plan.md](24-release-plan.md): release plan: PAL and v2.00 support, Expanded Quick Select compatibility
- [25-eqs-integration.md](25-eqs-integration.md): custom weapons on EQS wheels: framework slot service (0.53.0), EQS branch, risks, test steps
- [26-native-hud.md](26-native-hud.md): the game's own weapon box for a custom weapon in hand (0.54.0)
- [27-ammo-drops-plan.md](27-ammo-drops-plan.md): custom weapons in the crates' ammo drops (0.55-0.56: credit, named message, drops for weapons not in hand, `pickup_ammo`)
- [28-icons-in-mod-memory.md](28-icons-in-mod-memory.md): the icon slots in OpenRAC's mod memory, and icon swapping past 24 weapons (0.64.0)
- [29-vendor-pages.md](29-vendor-pages.md): pages at the vendor: the game's list first, custom weapons after it
- [30-icon-size.md](30-icon-size.md): why custom icons were blurry, what larger ones cost in mod memory, and how to try them (0.67.0)
- [MODDING-GUIDE.md](MODDING-GUIDE.md): how to make a custom weapon for the framework (for other modders)
- [31-page-groups.md](31-page-groups.md): weapon mods sharing a named page on the menus and at the vendor
- [32-gadgetron-vendor.md](32-gadgetron-vendor.md): which weapons the Gadgetron vendor sells (0.69.0)
- [33-xp-without-a-kill.md](33-xp-without-a-kill.md): `add_xp`, for XP that is not a kill's (0.70.0)
- [releases/](releases/): what is new in a release, put in its GitHub release notes by the workflow
- [../CHANGELOG.md](../CHANGELOG.md): release changes; 0.57.0 renamed the framework to Custom Weapon Framework (`custom-weapon-framework`), added Developer mode and the release workflow
| [research/registry-investigation.md](research/registry-investigation.md) | The first investigation: can RaC2 have an independent custom weapon registry |
| [research/framework-design.md](research/framework-design.md) | The framework architecture design (services, proxies, EQS contract, roadmap) |
| [research/project-notes.md](research/project-notes.md) | Quick-reference notes: addresses, key facts, conventions |

The two research files are exports of Claude Docs made before the prototype started. Where they
disagree with the numbered files (ids 15 and 52 as candidates, the "seller flags" reading of id
48, stats through a proxy's record), the numbered files are newer and were checked against source.
