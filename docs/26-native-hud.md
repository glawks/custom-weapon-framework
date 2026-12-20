# 26. The game's own weapon box for a custom weapon (0.54.0)

Asked for by the project owner on 19 Dec: the game's HUD instead of the framework's overlay panel.

## What the game's box reads

`UpdateItemStatusHud` (rac2-decomp `src/game/0034CEA0-menu-g8.c`, the same function that draws the
quick select HUD) handles the weapon in hand (`weapon_get_usable_selected`, 33 for a custom weapon)
like this:

| Part | Source | Custom weapon |
|---|---|---|
| Icon | row +0x3C | The bound weapon's icon (the framework sets it at bind) |
| Icon colour | `shop_choose_item_colors(item)` = level colour from row +0x04 | The look version of its level |
| Ammo text | `g_item_ammo_counts[item]` / row max ammo | ammo[33] and the cap, kept in step by the ammo sync |
| Bar (XP) | `xp[item] >> 5` / row +0x6C; full when +0x6C is 0 | **Was wrong**: xp[33] isn't the weapon's XP |

## 0.54.0

- That function calls `Item_Colors` for the selected item with no slot bar hidden. In that call
  the framework sets row 33 +0x6C to the weapon's XP span for its level and xp[33] to its
  progress << 5. Both are put back at the next `Item_Colors` call and every tick (the 0.45.0
  ring/wheel mechanism, so kill credit never sees them).
- Setting `native_hud` (on by default). The overlay panel (`hud`) is now off by default and kept as
  an option.
- Not native: the weapon's name (the game's box has none) and a level-up notice.

## 0.54.1 / 0.54.2: the box itself was hidden

Run 1 (0.54.1 log): the XP path ran (`HUD: ... test-b in hand: XP bar set`), but no weapon box
showed at all. `UpdateItemStatusHud` reads `present = row +0x00` for the weapon in hand **before**
its `Item_Colors` call, and draws the icon and the ammo only when it is set. Row 33 keeps +0x00 at
0 so the proxy stays out of the vendor and the menus.

0.54.2: while a custom weapon is in hand in play, row 33 +0x00 is 1 from the end of each framework
tick to the start of the next one, so the game's own tick in between sees it. The wheel's
name (0.48.0) does the same. The vendor's list build and a level load put it back first.

### Run (20 Dec, 0.54.2): PASS on all three discs

The game's weapon box shows the custom weapon's icon, ammo and XP bar (user).
