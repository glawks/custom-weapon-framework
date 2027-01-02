# 33. XP without a kill (0.70.0)

Status: built and unit tested. Not yet run in the game, merged or released.

Asked for by a weapon mod, and approved by the user on 2 Jan 2027: a shield weapon that earns XP for each
hit it stops. Until now a weapon got XP only from kills (`ProxyBackend`, from what the game adds to the
borrowed item).

## What the framework does

- `add_xp(weapon, amount)`, at the end of `orw_service_v1`, adds `amount` to the weapon's own XP
  (`Registry::add_xp`, which kills and Developer mode's test XP go through too). So the level-up, the full ammo
  it brings, the saving and the HUD's bar are the same.
- `amount` counts as `level_xp` does. `xp_scale` is for what the game gives for a kill, and is not applied.
- The weapon must be owned but need not be in hand, since a shield stands on after a weapon change.
- Nothing is logged for each call, only a level-up, as before.

## Compatibility

Nothing before it in the table has moved (`tests/service_input_test.cpp`). A mod that uses it checks the
table's `size`, and goes without on an older framework.

## To check in the game

1. With a mod that uses it: the weapon's XP bar grows without a kill, in hand and not.
2. It levels up that way, with the new level's name, look and full ammo.
3. Save, load: XP and level are kept.
