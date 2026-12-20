# 27. Custom weapons in the ammo drop pool (plan, 20 Dec)

Asked for by the project owner on 20 Dec. This is a plan only: nothing is built until it's approved.

## How the game drops ammo (rac2-decomp, NTSC-U v1.01)

- `crate_drop_loot` (`src/game/0030F7B0-loot-g8.c`) calls `PickAmmoDropItem` (func_002A68A8,
  `src/game/002A0430.c`), then `SpawnWeaponAmmoPickup` (func_003202E8) 1 or 2 times (1 in 5
  rolls gives 2). The only other caller is one Maktar arena script.
- `PickAmmoDropItem` takes every **owned** item 0..55 whose row has an ammo cap (excluding 0x1F,
  0x3D, 0x2D, 0x4D). It picks uniformly among those that aren't full, or among all of them if
  every one is full. Item 33 is owned only while a custom weapon is bound, so today **only the
  bound custom weapon** can get drops, and it counts as one weapon.
- The pickup is moby class 0xCDB. Its data (moby +0x68) holds the amount at +0x60 and the item at
  +0x68. `UpdateWeaponAmmoPickup` (func_0031FC28) collects it when the hero is close and
  `ammo[item] < row cap`. It adds the ammo with func_0026F740 and shows the row's
  "+N ammo" message (row +0x38/+0x3A). For 33 that's the bound look's name.
- None of these functions is an SDK hook point, so the framework can't change the pick itself.

## Proposed approach (no hooks)

1. **Re-pick each new crate pickup.** Each tick the framework finds new class 0xCDB pickups (by
   moby slot, the first tick it sees them). It picks again with the game's own rules over a
   wider pool: the stock weapons the game would use, plus every owned, available custom weapon
   with ammo as a separate entry. A stock result keeps a stock item. A custom result sets the
   item to 33 and the amount to the weapon's pickup amount, and the framework remembers which
   weapon the pickup is for. The stock-only odds stay the game's.
2. **Credit the right weapon.** When a tracked pickup is collected (it changes to state 2) and
   ammo[33] rose by k that tick, the framework gives those k rounds to the pickup's weapon
   instead of the one in hand, clamped to its cap.
3. **Its name in the message.** While a custom pickup is being collected, row 33's message ids
   point at a text slot holding "<name> ammo" (the vendor's text-slot method).
4. New optional desc field `pickup_ammo` (rounds per pickup), added at the end of the struct.
   0 means a default: about a tenth of the cap, at least 1.

## Risks

- **The game's collect check reads ammo[33] and row 33's cap, which belong to the weapon in
  hand.** A pickup for another custom weapon can't be collected while the custom weapon in hand
  is full. It stays on the ground, as a stock pickup does when its own weapon is full. To fix
  this, the framework would have to collect custom pickups itself (hero distance check, moby
  state). That's more code and needs per-disc hero offsets, so I'd leave it until we see
  whether the simple way is enough.
- **Shots and pickups in the same tick:** the ammo delta for the collect tick is read after the
  shot accounting. This needs a test with a rapid-fire weapon.
- The message text format (count + name) has to be confirmed with a probe.
- PAL and v2.00 need the pickup class, the data offsets and the message ids checked, as the A2
  disc check did for the other features.

## Steps

1. A read-only probe on NTSC-U: log each new 0xCDB pickup (item, amount), each collect (state 1
   to 2, ammo before/after) and the message ids. Run: break crates with a custom weapon bound.
2. The re-pick and credit (1, 2), with the setting `ammo_drops` (default on).
3. The name in the message (3), then `pickup_ammo` (4).
4. A disc check, then PAL and v2.00.

## Status

- Step 1 built in 0.55.0: `src/ammo_probe.hpp`, setting `ammo_probe` (default on, read-only).
  It logs lines starting `ammo probe:` for each new pickup (item, amount, message ids, bound
  weapon, pool not full / full), item and state changes (ammo before/after, ammo[33]) and
  pickups that go away. At most 200 lines per load. Run pending.
- Probe run 1 (NTSC-U, 20 Dec): the game already drops item 33 pickups while a custom weapon is
  bound (amount 1, message ids 7079/7079 = the look's), and collects them (state 1 -> 2), but
  ammo[33] showed no rise: the framework's per-tick ammo sync wrote the weapon's own count back
  over the game's +1, so the round was lost. Stock pickups (30, 42) behave as expected.
- 0.55.1: `credit_game_ammo` runs at the start of each tick, before the sync. A rise in ammo[33]
  over what the sync last wrote, for the same bound weapon, is added to that weapon (clamped to
  its cap). Writes by menus (set_proxy_ammo, paused sync), saves, binds and switches reset the
  baseline, so they never count. Unit test `test_game_ammo_pickup_credits_the_bound_weapon`.
  Effect: a 33 pickup now fills the weapon in hand. Steps 2-4 (drops for weapons not in hand,
  name in the message, `pickup_ammo`) are still to come.
- 0.55.1 run (20 Dec): the count still went up and back down, with no credit logged. Cause: the
  game calls Save_Serialize many times a second during play, and the framework's
  after_game_save sync wrote the weapon's count back between the pickup and on_tick. 0.55.2
  credits the rise first in before_game_save, before a shot (Weapon_TakeAmmo, custom_shot) and
  at the start of the backend tick. Test extended for the save and shot cases.
- 0.55.2 run: still lost, no credit line. Checked: the game's give is level function
  weapon_add_ammo (func_L00_002D3FB8, through hook stub 0x0026F740); it caps at the row the
  record byte points to, which for 33 is the row the framework writes (cap 20), so the cap is
  not the cause. 0.55.3 adds `ammo debug:` lines (with ammo_probe on, up to 150): each time the
  credit sees ammo[33] differ from what the framework last wrote, and each time the sync writes
  over a value it did not set. They show who moves ammo[33] after a pickup.
- 0.55.3 run (20 Dec): PASS. Pickups for the weapon in hand are credited (`ammo: +1 from the
  game` for test-b, +5/+13/+4 for test-a, all clamped to the cap). The earlier failed runs were
  the save-serialize sync (fixed 0.55.2). Message ids were the look's (7195 Mini-Nuke for test-b
  at level 3, 4612 Lancer for test-a), so the message named the look.
- 0.55.4 (step 3): while a custom weapon is bound, row 33's message ids (+0x38/+0x3A) point at
  text slots 4/5 (0x7F14/0x7F15); Text_ById answers them with the look's own message with the
  look's name (row +0x48) swapped for the weapon's (as is, else in capitals). Logged once as
  `pickup message: ...`. Debug lines now only for a known baseline.
- 0.55.4 run: empty message box, and no `pickup message` line: msg_box_init_localized's
  GetLocalizedString call does not go through the Text_ById hook, so it got the port's empty
  slot. 0.55.5 fills slots 4/5 ahead (each time the bound weapon or its look row changes),
  through the text function called by name, and only then points row 33's ids at them.
- 0.55.5 run: slots filled, but the look's message wraps part of the name in colour codes
  ("Got %d Ultra \x??Mini-Nuke\x?? ammo", name "Ultra Mini-Nuke"), so the plain search missed.
  0.55.6 finds the name with codes left out and puts the codes around the weapon's name.
- 0.55.6 run: PASS ("Got 1 Test Lobber ammo", name coloured as the game's).
- 0.56.0 (step 2 + `pickup_ammo`): `ammo_drops.hpp`, setting `ammo_drops` (default on; the probe
  now defaults off). Each new 0xCDB pickup is re-picked once: a game pick of 33 goes to a custom
  weapon (uniform over the owned ones with ammo, not-full first); a stock pick goes to a custom
  weapon with probability k/(n+k). The pickup gets item 33 and the weapon's amount
  (desc `pickup_ammo`, else cap/8, at least 1). On collect the backend asks the tracker which
  pickups reached state 2 and splits the rise in ammo[33] by their amounts, the rest to the bound
  weapon, then puts ammo[33] back to the bound weapon's count (0 with nothing bound: unbind now
  keeps a 0 baseline). For a custom pickup within 10 units of the held moby whose weapon isn't
  bound, row 33's cap is raised to ammo[33] + amount from the end of a tick to the start of the
  next (only when ammo[33] is at the cap), and text slots 4/5 get that weapon's message.
  Known: the extras-unlocked doubling of amounts isn't applied to custom amounts; a pickup for the
  full bound weapon collected while the cap is raised for another is wasted.
- 0.56.0 run: a Rifle pickup collected with the Lobber (19/20) in hand gave the Rifle 1 round:
  the game's add clamps ammo[33] to row 33's cap (the Lobber's 20). 0.56.1 raises the cap
  whenever ammo[33] + the pickup's amount would pass it, not only when ammo[33] is at the cap.
- 0.56.1 run (20 Dec, NTSC-U): PASS. A Rifle pickup with the Lobber in hand gave the Rifle its
  15 rounds, named "Test Rifle". Steps 1-3 done on NTSC-U; PAL and v2.00 in-game check next
  (same pickup class 0xCDB and data layout in the PAL and US2 decomp files).
- 20 Dec: PAL and NTSC-U v2.00 PASS (0.56.1): drops for a custom weapon not in hand, with a stock
  weapon or the wrench in hand. Crate ammo is done on all three discs.
