# Making a custom weapon for the Custom Weapon Framework

For mod authors. The framework's mod id is `custom-weapon-framework` (it was `openrac-weapons`
before 0.57.0; "openrac-weapons x.y" below means the framework's version x.y). Service v1,
Going Commando, SDK 1.42. Working example: [glawks/blaster-example](https://github.com/glawks/blaster-example)
(C, RACRL's RaC1 Blaster ported onto the framework; GPL-3.0, in its own repo).

## What the framework does for you

- Shows your weapon through a borrowed item id (33), so you never touch item
  rows, the inventory, the vendor or the save.
- Keeps its ammo, XP and level in its own save data.
- Gives kill XP to your weapon, not to the stock weapon whose look it borrows.
- Lets the player put it in hand from quick select or the Weapons screen's page 2, buy it
  and its ammo at the vendor, and blocks the stock fire.
- In **Developer mode** (setting, Developer section) adds two test weapons and a Custom
  weapons tab in OpenRAC's menu that can give, take away, put in hand and refill any custom
  weapon, yours included, and set its XP. Turn it on while you build your weapon.
- Lets crates drop its ammo, alongside the stock weapons' (section 10).

## What your mod does

The weapon itself: its shots, its model (optional), its sounds and its hits.

## 1. Manifest

```json
"requires": [{ "id": "custom-weapon-framework", "version": ">=0.57.0" }]
```

This makes your mod load after the framework. Add `"reads_games": ["rac1"]` if
you copy files from another game's prepared data.

## 2. Find the service and register

Include `include/openrac-weapons/service.h`. Look the service up in
`on_mods_loaded` (not in your load), and register before the game's first tick:

```c
static const orw_service_v1 *orw;
static uint32_t weapon;

static void on_trigger(void *user, const orw_trigger *t) {
    if (t->held && t->ready && orw->shoot(weapon) == ORW_OK) {
        /* fire one of your shots */
    }
}
static void find_framework(void *user) {
    openrac_service s = {.size = sizeof s};
    if (api->service_find(self, ORW_SERVICE_NAME, ORW_SERVICE_VERSION, &s) != OPENRAC_OK)
        return; /* framework missing */
    orw = s.table;
    orw_weapon_desc d = {.size = sizeof d,   /* fields in declaration order (C++ needs it) */
        .owner = "my-mod", .id = "my-mod/my-gun", .name = "My Gun",
        .description = "What it does.",
        .look = 42,              /* stock weapon whose hand pose it borrows */
        .flags = ORW_FIRE_CUSTOM,
        .cooldown_seconds = 0.1f,
        .max_ammo = 200, .starting_ammo = 100,
        .level_count = 3, .level_xp = {3000, 9000},
        .level_max_ammo = {200, 250, 300},
        .price = 2500, .ammo_price = 5,
        .vendor_planet = 0,      /* sold from the start */
        .pickup_ammo = 10};      /* rounds per crate pickup (0: an eighth of the cap) */
    orw->register_weapon(&d, on_trigger, NULL, &weapon);
}
/* in openrac_mod_load: */
api->on_mods_loaded(mod, find_framework, NULL);
```

In C++: `mod.service<orw_service_v1>(ORW_SERVICE_NAME, 1)` in `on_mods_loaded`.

The service is `custom-weapon-framework/registry` (`ORW_SERVICE_NAME`). Framework versions
before 0.57.0 offered it as `openrac-weapons/registry` (`ORW_SERVICE_NAME_OLD`); to work with
those too, try that name when the first is not found, and leave `requires` out (or make it
optional) so your mod still loads.

Ids are `<your mod id>/<name>`: lowercase letters, digits, `-` and `_`.

## 3. Firing

With `ORW_FIRE_CUSTOM` the framework calls your trigger callback every tick
your weapon is in hand, with `held`, `pressed`, `ammo`, `level` and `ready`.
Call `shoot()` once per shot: it takes the ammo and starts the cooldown. If you
keep your own fire rate, set `cooldown_seconds` to 0.

Don't read the fire button (Circle) in your own `on_pad`: the framework masks it
first, so you'd never see it pressed.

## 4. Hits and XP

Post every hit of your weapon through the framework, not with the port's
`moby_hit` (since 0.58.0):

```c
/* before: api->moby_hit(self, &hit); */
orw->post_hit_ex(weapon, (const orw_hit *)&hit);  /* same fields, same mask */
```

`orw_hit` has the same layout as `openrac_hit`, so the hit you already build
goes through unchanged: victim, attacker, mask (0x10001, 0x10000, ...),
damage, position and velocity. An attacker of -1 means the hero's held
weapon. The framework notes which weapon made the hit, so when that enemy
dies its XP goes to your weapon even if the player has switched to another
custom weapon in the meantime (bombs, minions, slow bolts). Check the service
table's `size` before using `post_hit_ex`; on an older framework fall back to
`moby_hit`.

`post_hit(weapon, victim_slot, damage, pos, vel)` is the short form: the
held weapon as attacker and mask 0x10001.

A hit posted with `moby_hit` still counts, but the framework can't see it: its
kill goes to the custom weapon that fired last (`shoot`), or the one in hand.
Crates never give XP.

Since 0.70.0, `add_xp(weapon, amount)` gives XP for something other than a kill, such as a hit that a shield
stops. `amount` counts as `level_xp` does, without your `xp_scale`, and the weapon need not be in hand. An
older framework doesn't have it, so check the table's `size`:

```c
if (orw->size >= offsetof(orw_service_v1, add_xp) + sizeof orw->add_xp)
    orw->add_xp(weapon, 32);
```

## 5. Model in hand (optional)

- **Let the framework do it:** set `model_game` and `model_source` (for example
  `"rac1"`, `"level_00/mobys/moby_168.glb"`), plus scale, offset and rotation.
  Animate it with `model_animate`, and get its matrix with `model_frame` (for
  the muzzle).
  Since 0.59.0, leave `model_game` out to use a .glb of your own mod's folder
  (`model_source = "assets/my-gun.glb"`), and give `level_model_source` (and `level_model_scale`)
  for a gun that changes with its level. A 0.58.0 framework shows the look's gun instead, so
  require 0.59.0 if that matters. Since 0.60.0, `level_name` gives a level a name of its own, and since
  0.61.0 `level_menu_picture` its own picture on the Weapons screen.
- **Do it yourself:** leave the model fields empty, then `prop_create` and
  `prop_attach` to hero joint 56. Hide the stock held moby with **both**
  `moby_hide` and `moby_visuals(class -1)`: one alone isn't enough.

## Pitfalls we hit

- The SDK packager only puts the manifest, your library, the README* and
  LICENSE* files, and a declared `"assets"` folder in the zip. Other files
  (billboards, sounds) must be embedded and written out at load.
- Find your mod's folder with `api->plugins_folder()` + `/<mod id>`, not
  from the DLL's own path.
- The rac2 port gives mods no `collision_line` and no `particle_spawn_ex`. Use
  `collision_triangles` and props, with blend ADD for glows.
- Don't borrow item ids yourself. Phase 1 found item 15 and several others
  unsafe. The framework only uses ids the probe cleared.
- `on_moby_hit` can only be taken by one mod.

## 6. Other calls and the catalog

The service table is grouped: registering, catalog, owning and holding, firing, model and icon.

- `grant(weapon)` gives the weapon without putting it in hand. Use it for a pickup or a shop.
- `add_ammo(weapon, amount, &leftover)` adds rounds, clamped to the cap. Use it for ammo pickups.
- `equip(weapon)` puts an owned weapon in hand; `grant_and_equip` does both.
- `find(id, &handle)` looks a weapon up by its id string.
- `count()` and `describe(weapon, &entry)` list every registered weapon (id, name, icon, owned, in hand, and the game item it shows as). These are for mods that show weapons rather than add them, such as a weapon wheel. Remember that every custom weapon shows as the same game item (33), so a wheel must not treat that item as a stock weapon.
- Since 0.53.0, `slot_weapon`, `set_slot_weapon` and `claim_quick_select` are for a wheel that shows more pages by swapping items into the game's 8 quick select slots (as EQS does). Each time it writes a page, it tells the framework which custom weapon each slot stands for. See docs/25.

- Since 0.63.0, `level_info`, `menu_page` and `claim_page_label` are for a mod that draws the pause menu its own way (as Native+ does): a weapon's level and XP progress, which page of the weapon grid shows and what is in its cells, and drawing the "Page 1/2" line in its own place. There are as many pages as the owned custom weapons need, 24 a page (since 0.65.0; one before), and each page group starts its own, so use `page_count`. `group` (since 0.68.0) names the shown page's group; an older framework refuses the longer struct, so set `size` to `offsetof(orw_menu_page, group)` if you support one. On page 2 and later every cell holds the same game item, and the framework gives each its own icon, colours and XP bar while the game draws it, so don't draw page 1's icons there.

## 7. Selling it at the vendor

Set `price` (bolts) and the weapon is sold at the vendor, drawn by the game like its own entries. Page 1 of the vendor is the game's own list; custom weapons start on page 2 (L2/R2), 64 entries a page (since 0.66.0). A price of 0 means not sold. Set `vendor_planet` to a RaC2 level id and it is only sold once the player has visited that planet or a later one of the story (the game's own visited flags; before 0.66.2 only that planet counted); 0 sells it from the start. Once a player owns it, the vendor sells its ammo at `ammo_price` bolts a round.

The Gadgetron vendor on Barlow, where the game sells its RaC1 weapons, sells only the custom weapons that ask for it. Set `vendor` (since 0.69.0):

- `ORW_VENDOR_MEGACORP` (0, the default): the normal vendors, not the Gadgetron one.
- `ORW_VENDOR_GADGETRON`: only the Gadgetron vendor.
- `ORW_VENDOR_BOTH`: both.

Ammo is sold at every vendor whichever you choose. `vendor_planet` still counts, so leave it 0 for Gadgetron unless the weapon should come later than Barlow. A framework before 0.69.0 ignores the field and sells every weapon at both.

```c
.price = 2500, .ammo_price = 5,
/* ... the fields in between ... */
.vendor = ORW_VENDOR_GADGETRON};   /* the last field set: it is at the end of the struct */
```

The vendor's preview shows the weapon's own model. It uses `menu_model_game`/`menu_model_source` (a .glb in an installed game's prepared data, with `menu_model_scale`, `_offset`, `_rotation`), else `model_game`/`model_source`, else the look's model. A weapon that draws its own hand model (as the Blaster example does) passes only the `menu_model_*` fields. The framework sizes and places the preview itself: it scales the mesh to the size of the look weapon's own stock mesh (box diagonal) and raises or lowers it along the spin axis so its middle is as high as the stock weapon's would be. `menu_model_scale` is only a fallback for when the stock mesh cannot be found; authors give the turn (`menu_model_rotation`) so the model stands upright. In Developer mode the settings `vendor_model_scale` and `vendor_model_turn_x/y/z` scale and turn it live, to find the values to bake in.

## 7a. Sharing a page with other weapons

Set `page_group` (since 0.68.0) to a name such as `"RaC3"` or `"My megapack"`: up to 24 plain ASCII characters.

- Weapons with the same group share pages on the Weapons screen, in the Quick Select editor and at the vendor, whichever mods they come from. Capitals, spaces, `-` and `_` make no difference, so "RaC3" and "rac 3" are one group; the first weapon registered decides the spelling shown.
- A group starts a new page and goes on to the next when it is full. It has no page while none of its weapons are owned (or, at the vendor, on sale).
- Only the group's weapons are on its pages. Leave it null and the weapon is on the pages after them, with every other weapon that has no group.
- A name that is too long or not plain ASCII is ignored, with a line in the log. An older framework ignores the field too, so there is nothing to check.

## 8. Its picture on the Weapons screen

Set `menu_picture` (since 0.39.0) to a PNG in your mod's folder, for example `"assets/my-gun.png"` with `"assets": "assets"` in your manifest so the packager ships it. Any size works: the framework fits it into the picture's 3:2 frame (kept in shape, the rest see-through), paints a 256-colour 256 by 256 copy into the game's own picture while your weapon is under the cursor, and gives the port a 1024 by 1024 copy so it is drawn sharp. A picture already drawn at 3:2 with its own background (like the game's blue blueprints) fills the frame.

## 9. Its icon

Set `icon_picture` (since 0.41.0) to a PNG in your mod's folder, or call `set_icon_pixels(weapon, rgba, width, height)` with pixels you already have. Any size, and 256 by 256 is best: the framework fits it into a square (kept in shape, the rest see-through), and OpenRAC draws its colours at up to 256 by 256. A small picture such as 32 by 32 looks blocky or blurry on screen. The outline is kept at 32 by 32, as the game's own icons are (docs/30). The framework owns the game's icon tables: after each level load it puts every custom weapon's icon in, in one batch, and shows it in the quick select wheel, the HUD and the menus. Your mod must not write the icon tables itself. At most 32 custom icons show at once (a full page and the 8 quick select slots); with more weapons, the ones on screen come first and the rest show their look's icon. On an OpenRAC without `guest_block` (interface 1.43), a level whose HUD memory is nearly full may fit fewer. See docs/28.

## 10. Ammo from crates

Since 0.56.0 crates can drop ammo for every owned custom weapon that uses ammo, not only the one in hand. Each gets about the same odds as a stock weapon, with weapons that aren't full first, as in the game. Set `pickup_ammo` to the rounds one pickup gives; 0 means an eighth of the weapon's ammo cap (at least 1). The pickup message uses the game's text for the weapon's look, with your weapon's `name` in place of the look's. The player can turn this off with the setting `ammo_drops`.

## Service stability

Version 1 was laid out afresh in openrac-weapons 0.37.0, before any mod was published; a mod built against a `service.h` from before that must be rebuilt (its weapons are refused with "a short or empty description"). Since 0.59.0 the framework takes every description from 0.37.0 on, however much shorter than its own; 0.58.0 and before refuse one shorter than theirs. 0.41.0 replaced `set_icon` with `set_icon_pixels` in place (experimental work; rebuild against the new `service.h`). Otherwise, from 0.37.0 on, calls and fields already in `service.h` keep their meaning, type and place. New ones are only added at the end of a table or struct, marked with the version that added them, and never in the old struct's tail padding; check `size` before using them. A change that can't be made that way becomes version 2, offered beside version 1. The framework itself is still 0.x and changes inside freely.

## Limits today

- One borrowed id: only one custom weapon can be in hand at a time.
- Equip from the quick select wheel, the pause menu's Weapons page 2, or (Developer mode) OpenRAC's menu. The wheel has 8 slots; EQS 2.1.1 adds custom weapons to its extra wheels (docs/25).
- The framework and all its features (wheel, menu pages, pictures, vendor, icons, HUD, crate
  ammo) run on NTSC-U v1.01, PAL and NTSC-U v2.00. Your weapon's own hard-coded
  addresses decide which discs it supports.
