/* The Custom Weapon Framework's service for other mods. Version 1 (layout of 0.41.0).
 *
 * The framework's mod id is custom-weapon-framework; before 0.57.0 it was openrac-weapons, and
 * "openrac-weapons x.y.z" below means the framework's version x.y.z. A mod that should also work
 * with a framework older than 0.57.0 can look for ORW_SERVICE_NAME_OLD when ORW_SERVICE_NAME is
 * not found.
 *
 * SPDX-License-Identifier: MIT
 *
 * A mod that adds a custom weapon finds this table in its on_mods_loaded callback:
 *
 *     const orw_service_v1* orw = mod.service<orw_service_v1>(ORW_SERVICE_NAME, 1);
 *
 * and registers its weapons there (registration closes at the game's first tick). openrac-weapons
 * shows each one through its borrowed item id, keeps its ammo, XP and levels in its own save data,
 * and credits its kills. A weapon with ORW_FIRE_CUSTOM fires nothing of the game's: the framework
 * hands the fire button to the weapon's trigger callback each tick it is in hand, and the weapon
 * fires its own shots, asking `shoot` for each (ammo and fire rate) and posting hits with
 * `post_hit` (the game counts them as the weapon in hand, so kills give it XP).
 *
 * Every call is from the game thread (a mod's tick or the trigger callback). Handles are 1 up;
 * 0 is none. Calls return ORW_OK (0) or a negative ORW_E_* value.
 *
 * Stability: version 1 was laid out afresh in openrac-weapons 0.37.0 (no mods had been published).
 * 0.41.0 replaced set_icon with set_icon_pixels in place (experimental work, decided by the
 * project owner: no older layout is kept; rebuild against this file). Otherwise, from now on nothing in this file changes meaning, type or place: new calls and new struct fields
 * are only added at the END, so a mod checks a table's or struct's `size` before using anything
 * marked "Since openrac-weapons x.y.z", and a new field starts at or after the struct's old
 * sizeof. A change that cannot be made that way becomes version 2, offered beside version 1.
 *
 * RaC2 only: `look` and `post_hit`'s victim are RaC2's item ids and moby slots.
 *
 * Catalog: a mod that shows weapons rather than adds them (a weapon wheel such as
 * EQS) lists them with `count` and `describe`, finds one with `find`, and equips one with `equip`.
 * A wheel with more pages also tells the framework which weapon each quick select slot stands for
 * (`set_slot_weapon`, since 0.53.0; see there).
 * Every registered weapon shows in the game as the borrowed item `item` (one item for all of
 * them), so a mod that puts items in quick select slots must not treat that item as a stock one.
 */
#ifndef OPENRAC_WEAPONS_SERVICE_H
#define OPENRAC_WEAPONS_SERVICE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ORW_SERVICE_NAME "custom-weapon-framework/registry"  /* since 0.57.0; before: "openrac-weapons/registry" */
#define ORW_SERVICE_NAME_OLD "openrac-weapons/registry"            /* the framework before 0.57.0 (id openrac-weapons) */
#define ORW_SERVICE_VERSION 1u

#define ORW_OK 0
#define ORW_E_INVALID (-1)    /* a bad argument or definition (the log says which field) */
#define ORW_E_CLOSED (-2)     /* registration is closed */
#define ORW_E_DUPLICATE (-3)  /* that id is registered already */
#define ORW_E_NOT_IN_HAND (-4) /* the weapon is not the one in hand */
#define ORW_E_NO_AMMO (-5)
#define ORW_E_COOLDOWN (-6)
#define ORW_E_UNAVAILABLE (-7) /* not owned, switched off, or the game cannot act now */

/* orw_weapon_desc.flags */
#define ORW_FLAG_STARTS_OWNED 0x1u
#define ORW_FLAG_DRY_FIRE 0x2u   /* selectable with no ammo left */
#define ORW_FIRE_CUSTOM 0x4u     /* the weapon fires its own shots (the trigger callback) */

/* orw_weapon_desc.vendor (since 0.69.0) */
#define ORW_VENDOR_MEGACORP 0    /* the normal vendors, not the Gadgetron one */
#define ORW_VENDOR_GADGETRON 1   /* only the Gadgetron vendor (Barlow), as the game's RaC1 weapons */
#define ORW_VENDOR_BOTH 2        /* the normal vendors and the Gadgetron one */

#define ORW_MAX_LEVELS 8

/* A weapon to register. Strings are copied. Zero any field you do not use. */
typedef struct orw_weapon_desc {
    uint32_t size;            /* sizeof(orw_weapon_desc). Since 0.59.0 the framework also takes the
                                 shorter ones of mods built against an older copy of this file:
                                 the fields they lack count as 0 */

    /* Who it is. */
    const char* owner;        /* the registering mod's id */
    const char* id;           /* "<owner>/<name>", lowercase letters, digits, '-', '_' */
    const char* name;         /* shown in the HUD and menus (see also `level_name`) */
    const char* description;  /* the vendor's description line */

    /* How it behaves. */
    uint32_t look;            /* RaC2: the stock weapon whose hand pose (and fire, without
                                 ORW_FIRE_CUSTOM) it borrows: item | versions << 8 */
    uint32_t flags;           /* ORW_FLAG_*, ORW_FIRE_CUSTOM */
    float cooldown_seconds;   /* between two shots */

    /* Ammo. */
    int32_t max_ammo;         /* 0 endless (with levels: level_max_ammo instead) */
    int32_t starting_ammo;

    /* Levels: 0, or 2..ORW_MAX_LEVELS with the XP to reach each and the ammo cap at each. */
    uint32_t level_count;
    uint32_t level_xp[ORW_MAX_LEVELS - 1];       /* XP to reach level 2, 3, ... */
    int32_t level_max_ammo[ORW_MAX_LEVELS];      /* the ammo cap at each level */
    float xp_scale;           /* 0 means 1: a kill's XP times this */

    /* The vendor. */
    int32_t price;            /* bolts for the weapon; 0 not sold */
    int32_t ammo_price;       /* bolts a round; 0 no ammo sold */
    int32_t vendor_planet;    /* RaC2 level id: sold once the player has been there or, since
                                 0.66.2, on a later planet of the story (the game's visited
                                 flags); 0 from the start */

    /* Its own model in hand (optional): a .glb in the prepared data of an installed game,
     * `model_game` ("rac1") and the path under port/<version>/ ("level_00/mobys/moby_168.glb").
     * openrac-weapons copies it (and the pictures it names) into its own folder at registration.
     * Without it, the look's model is held.
     * Since 0.59.0: with `model_source` and no `model_game`, the .glb is one of the registering
     * mod's own, a path under <plugins folder>/<owner>/ ("assets/my-gun.glb"). It is copied the
     * same way, and may be a file the mod made there before it registers. Older frameworks hold
     * the look's model instead. */
    const char* model_game;
    const char* model_source;
    float model_scale;        /* 0 means 1 */
    float model_offset[3];
    float model_rotation[3];  /* degrees, x then y then z */

    /* A model for menus only (optional; the vendor's preview), found and copied as model_*. For
     * a weapon that draws its own hand model and so passes no model_*. Without it, menus use
     * model_* if given, else the look's own model. The vendor fits its size and height itself. */
    const char* menu_model_game;
    const char* menu_model_source;
    float menu_model_scale;       /* 0 means 1; used only when the look's stock mesh can't be measured */
    float menu_model_offset[3];
    float menu_model_rotation[3]; /* degrees, x then y then z */

    /* Since openrac-weapons 0.39.0 (read only when `size` reaches it): its picture on the Weapons
     * screen (optional), a PNG; a relative path is under the registering mod's own folder
     * (<plugins folder>/<owner>/, e.g. "assets/my-gun.png"). Any size: it is fitted, kept in
     * shape, into the picture's 3:2 frame (the rest see-through), drawn at the game's 256 by 256
     * and given to the port at 1024 by 1024 so it shows sharp. Without it, the look's picture (see also `level_menu_picture`). */
    const char* menu_picture;

    /* Since openrac-weapons 0.41.0: its icon (optional; the quick select wheel, the HUD and the
     * menus), a PNG found as menu_picture is. Any size: fitted, kept in shape, into the game's 32
     * by 32 and made into 256 colours. The same as calling set_icon_pixels. Without either, the
     * look's icon. */
    const char* icon_picture;

    /* Since openrac-weapons 0.56.0: rounds in one of the crates' ammo pickups for this weapon.
     * 0 means an eighth of its ammo cap (at least 1). Custom weapons that use ammo share the
     * crates' drops with the stock weapons (each about the same odds). */
    int32_t pickup_ammo;
    int32_t reserved0;        /* 0 (the room older copies of this file leave here) */

    /* Since 0.59.0: a model in hand for each level (optional), found as `model_source` is, in the
     * same place (`model_game`, or the mod's own folder). Null: that level holds `model_source`'s.
     * The scale is times `model_scale`, 0 meaning 1; offset and rotation are the same at every
     * level. A level-up changes the model at once. */
    const char* level_model_source[ORW_MAX_LEVELS];
    float level_model_scale[ORW_MAX_LEVELS];

    /* Since 0.60.0: the name at each level (optional), shown everywhere in place of `name` while the
     * weapon has that level. Null or "": `name`. The `id` stays the same. */
    const char* level_name[ORW_MAX_LEVELS];

    /* Since 0.61.0: the Weapons screen's picture at each level (optional), found and fitted as
     * `menu_picture` is. Null, or one that can't be read: `menu_picture`. Each is read the first time it is
     * shown, so its file must still be there. */
    const char* level_menu_picture[ORW_MAX_LEVELS];

    /* Since 0.68.0: the page group (optional), such as "RaC3" or "My megapack": up to 24 printable
     * ASCII characters. Weapons that give the same group share pages on the Weapons screen, in the
     * Quick Select editor and at the vendor, whichever mods they come from, and the page line shows
     * its name. Capitals, spaces, '-' and '_' make no difference. A group starts a new page, and
     * takes more when it is full; nothing else is on its pages. Null or "": the weapon is on the
     * pages after the groups', with the others that have none. A name that can't be used counts
     * as none (the log says so). */
    const char* page_group;

    /* Since 0.69.0: which vendors sell the weapon (only matters with a `price`): ORW_VENDOR_MEGACORP
     * (0), ORW_VENDOR_GADGETRON or ORW_VENDOR_BOTH. `vendor_planet` still counts as well. Its ammo is
     * sold at every vendor whichever it is. Another value counts as 0 (the log says so). Older
     * frameworks sell every weapon at both. */
    int32_t vendor;
    int32_t reserved1;        /* 0 */
} orw_weapon_desc;

/* What the trigger callback is told each tick the weapon is in hand. */
typedef struct orw_trigger {
    uint32_t size;
    uint32_t weapon;          /* the handle */
    int32_t held;             /* the fire button is down */
    int32_t pressed;          /* it went down this tick */
    int32_t ammo;
    uint32_t level;           /* 1 the first */
    int32_t ready;            /* shoot would succeed now (ammo and cooldown) */
    float tick_seconds;       /* this disc's tick (1/60 NTSC, 1/50 PAL) */
} orw_trigger;
typedef void (*orw_trigger_fn)(void* user, const orw_trigger* trigger);

/* A hit for post_hit_ex (since 0.58.0). The same layout as the SDK's openrac_hit (OpenRAC
 * interface 1.9+), so a mod that builds an openrac_hit for moby_hit can pass it as it is. */
typedef struct orw_hit {
    uint32_t size;       /* sizeof(orw_hit) (or sizeof(openrac_hit)) */
    int32_t victim;      /* moby slot */
    int32_t attacker;    /* moby slot; -1: the hero's held weapon, as post_hit uses */
    uint32_t mask;       /* the game's hit kind, passed on unchanged (e.g. 0x10001, 0x10000) */
    float damage;
    float position[3];
    float velocity[3];
} orw_hit;

typedef struct orw_weapon_info {
    uint32_t size;
    int32_t owned;
    int32_t in_hand;
    int32_t ammo;
    int32_t max_ammo;
    uint32_t xp;
    uint32_t level;
} orw_weapon_info;

/* A weapon as the catalog describes it. Strings stay valid for the whole run. */
typedef struct orw_catalog_entry {
    uint32_t size;            /* set to sizeof(orw_catalog_entry) before the call */
    uint32_t weapon;          /* the handle */
    const char* id;           /* "<owner>/<name>" */
    const char* name;
    const char* description;
    uint32_t icon;            /* the game icon key it is shown with on this level (its own, or its look's) */
    int32_t item;             /* the borrowed game item it shows as (33 on RaC2) */
    int32_t owned;
    int32_t available;        /* owned and not switched off: it can be equipped */
    int32_t in_hand;
} orw_catalog_entry;

/* Since 0.63.0: how far a weapon has levelled (level_info). */
typedef struct orw_level_info {
    uint32_t size;            /* set to sizeof(orw_level_info) before the call */
    uint32_t level;           /* 1 the first */
    uint32_t level_count;     /* 1: it doesn't level up */
    uint32_t xp_into;         /* XP since this level was reached */
    uint32_t xp_span;         /* XP from this level to the next; 0 at the last */
} orw_level_info;

/* Since 0.63.0: the page the framework shows on the pause menu's weapon grid (menu_page). */
#define ORW_SCREEN_NONE 0u
#define ORW_SCREEN_WEAPONS 1u        /* the Weapons screen */
#define ORW_SCREEN_QUICK_SELECT 2u   /* the Quick Select editor */
#define ORW_PAGE_CELLS 24
typedef struct orw_menu_page {
    uint32_t size;            /* set to sizeof(orw_menu_page) before the call. Since 0.68.0 the
                              * framework also takes the shorter one of an older copy of this file */
    uint32_t screen;          /* ORW_SCREEN_*: the grid screen open now */
    uint32_t page;            /* 1: the game's own weapons; from 2: custom weapons */
    uint32_t page_count;      /* 1 while no custom weapon can be shown; grows by one for
                              * every 24 owned (since 0.65.0; at most 2 before), and each page
                              * group starts a page of its own (since 0.68.0) */
    uint32_t weapon[ORW_PAGE_CELLS]; /* the custom weapon in each cell, by row, 4 a row (0: none) */
    char prev_label[16];      /* the button to the page before and to the next, as the player's */
    char next_label[16];      /* device names them ("LT", "R2", "V") */
    char group[32];           /* since 0.68.0: the shown page's group, "" for none. An older
                              * framework refuses this longer struct: give it a `size` up to here */
} orw_menu_page;

typedef struct orw_service_v1 {
    uint32_t size; /* sizeof(orw_service_v1) */

    /* Registering (until the game's first tick). */
    /* Registers a weapon; `trigger` (with `user`) is called for an ORW_FIRE_CUSTOM one. Writes
     * its handle into *out. */
    int32_t (*register_weapon)(const orw_weapon_desc* desc, orw_trigger_fn trigger, void* user, uint32_t* out);

    /* Catalog. */
    /* How many weapons are registered: their handles are 1 to count. Final once registration
     * closes. */
    uint32_t (*count)(void);
    /* The handle of the weapon with this id, into *out. ORW_E_INVALID when there is none. */
    int32_t (*find)(const char* id, uint32_t* out);
    /* Fills *out (set out->size first) for a weapon. */
    int32_t (*describe)(uint32_t weapon, orw_catalog_entry* out);
    int32_t (*info)(uint32_t weapon, orw_weapon_info* out);

    /* Owning and holding. */
    /* Gives the weapon (with its starting ammo the first time) without putting it in hand. */
    int32_t (*grant)(uint32_t weapon);
    /* Puts an owned weapon in hand (at the next tick, through the wrench as the menus do).
     * ORW_E_UNAVAILABLE when it is not owned or is switched off. */
    int32_t (*equip)(uint32_t weapon);
    /* grant, then equip. */
    int32_t (*grant_and_equip)(uint32_t weapon);
    /* Adds `amount` rounds (negative takes), clamped to 0..its cap. *leftover (may be null) gets
     * what did not fit. */
    int32_t (*add_ammo)(uint32_t weapon, int32_t amount, int32_t* leftover);

    /* Firing (ORW_FIRE_CUSTOM). */
    /* Takes one shot's ammo and starts the cooldown, as the game's own shot would. */
    int32_t (*shoot)(uint32_t weapon);
    /* Posts a hit to the moby in `victim` (a slot, as moby_list names it), with the hero's held
     * weapon as the attacker and the game's usual mask (0x10001). The kill's experience goes to
     * `weapon`, even if the player has switched weapons before the enemy dies (since 0.58.0;
     * before, `weapon` had to be in hand and the kill went to whatever was in hand). `weapon`
     * must be owned. `position` and `velocity` may be null. To choose the mask or attacker, use
     * post_hit_ex. */
    int32_t (*post_hit)(uint32_t weapon, int32_t victim, float damage, const float position[3],
                        const float velocity[3]);

    /* Its model and icon. */
    /* Where the weapon's model was drawn last: its 4 by 4 matrix (column-major, model to world).
     * ORW_E_UNAVAILABLE when no model of its is shown. */
    int32_t (*model_frame)(uint32_t weapon, float out[16]);
    /* Moves its model in the hand (scale 0 means 1; offset in game units; rotation in degrees). */
    int32_t (*set_model_placement)(uint32_t weapon, float scale, const float offset[3], const float rotation[3]);
    /* Poses its model (a skinned .glb) at `seconds` into its animation `clip` (the clip's index
     * in the .glb), looped if `loop`. ORW_E_UNAVAILABLE when no model of its is shown. */
    int32_t (*model_animate)(uint32_t weapon, int32_t clip, float seconds, int32_t loop);
    /* Since openrac-weapons 0.41.0 (replaces set_icon): the weapon's own icon, as pixels: `rgba`
     * is width by height (1 to 4096 each), 4 bytes a pixel, copied. The framework owns the game's
     * icon tables: it fits the picture into 32 by 32, makes it 256 colours and puts every custom
     * icon into the tables itself, in one batch after each level load (docs/23). A mod never
     * writes the icon tables. Call it once (at registration or later); a later call replaces the
     * icon from the next level load. On a level whose HUD memory is too full, a weapon may show
     * its look's icon (the framework logs it). */
    int32_t (*set_icon_pixels)(uint32_t weapon, const uint8_t* rgba, int32_t width, int32_t height);

    /* Since openrac-weapons 0.53.0 (check `size` first): quick select, for a mod that shows more
     * than the game's 8 slots by swapping pages of items into them (a weapon wheel such as EQS).
     * Every custom weapon is the same game item in a slot (the catalog's `item`), so the framework
     * keeps which weapon each of the 8 slots stands for. Slots are 0 to 7, as the game numbers
     * the quick select slots. */
    /* The custom weapon slot `slot` stands for now, into *out (0: none). */
    int32_t (*slot_weapon)(int32_t slot, uint32_t* out);
    /* Says that slot `slot` now stands for `weapon` (0: no custom weapon). Call it whenever the
     * slots change hands: after writing the catalog's item into the slot (and the wheel's cache,
     * with the weapon's catalog icon) for another page, and again when putting a page back. Only
     * the framework's map changes: the caller writes the game's slots. With no custom weapon
     * bound, `weapon` is bound so the game draws its slot. Cheap and quiet (it may be called every
     * pad report). ORW_E_UNAVAILABLE when the weapon is not owned or is switched off. */
    int32_t (*set_slot_weapon)(int32_t slot, uint32_t weapon);
    /* `on` nonzero: the caller places custom weapons in its pages, so the framework stops putting
     * a newly bound weapon in an empty slot by itself, its Quick Select editor page writes only the
     * editor's ring (the caller copies the ring into its page), and closing the wheel on the same
     * slot number as last time counts as a new pick (it may be another page's slot). 0 gives it
     * back. Call it from on_mods_loaded. */
    int32_t (*claim_quick_select)(int32_t on);

    /* Since 0.58.0 (check `size` first): posts `hit` to the game exactly as the port's moby_hit
     * would (victim, attacker, mask, damage, position, velocity unchanged; attacker -1 is filled
     * with the hero's held weapon) and notes that `weapon` made it, so the enemy's kill gives its
     * experience to `weapon` even after a switch. Use it in place of moby_hit for every hit of a
     * custom fire weapon. `weapon` must be owned. ORW_E_INVALID for a bad weapon or hit,
     * ORW_E_UNAVAILABLE when the game refused the hit. */
    int32_t (*post_hit_ex)(uint32_t weapon, const orw_hit* hit);

    /* Since 0.63.0 (check `size` first): for a mod that draws the game's menus its own way. */
    /* The weapon's level, how many it has, and its XP towards the next. */
    int32_t (*level_info)(uint32_t weapon, orw_level_info* out);
    /* What the weapon grid shows now. While `page` is 2 or more the game draws its cells from the
     * framework (every one is the catalog's `item`): nothing of page 1's belongs over them. */
    int32_t (*menu_page)(orw_menu_page* out);
    /* `on` nonzero: the caller shows the page and its buttons itself, so the framework stops
     * drawing its "Page 1/2" line. 0 gives it back. Cheap: it may be called every tick. */
    int32_t (*claim_page_label)(int32_t on);

    /* Since 0.70.0 (check `size` first): gives `weapon` `amount` of experience for something other
     * than a kill, such as a hit a shield stops. `amount` is counted as level_xp is, and the
     * weapon's xp_scale is not applied. It levels up as from a kill. The weapon must be owned but
     * need not be in hand (ORW_E_UNAVAILABLE when it is not owned). Don't call it for kills:
     * post_hit and post_hit_ex give theirs. Call it once the level runs, not while a save loads. */
    int32_t (*add_xp)(uint32_t weapon, uint32_t amount);
} orw_service_v1;

#ifdef __cplusplus
}
#endif

#endif
