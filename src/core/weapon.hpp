// The custom weapon framework's core types: what a weapon is, independent of any game.
//
// Nothing in src/core includes an SDK or game header, and no native item id appears here. A game
// backend (src/backend/<game>/) maps weapons onto the engine; the core never knows how.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace orw {

// A registered weapon for this session: 1 up, in registration order; 0 is "none". Stable from
// registration until the program ends. Never saved and never sent over a network: the weapon's
// string id is what lasts.
using Handle = std::uint32_t;
inline constexpr Handle kNoWeapon = 0;

// What a call returns. Mirrors OpenRAC's own result codes where one exists.
enum class Result {
    Ok,
    InvalidId,      // the id is malformed or not under the caller's mod id
    InvalidField,   // another field of the definition is out of range
    Taken,          // the id is registered already
    Closed,         // registration is closed (after on_mods_loaded)
    Unknown,        // no such weapon
    NotOwned,       // the weapon is not owned
    NotAvailable,   // the weapon is owned but switched off (locked, out of ammo, ...)
    Cooldown,       // the weapon is still cooling down
    NoAmmo,         // not enough ammo for a shot
    BadData,        // saved data that cannot be read
};

const char* to_string(Result r);

// Levels: a weapon has 1 + level_xp.size() levels, at most kMaxLevels.
inline constexpr std::size_t kMaxLevels = 8;

// Bits of WeaponDef::flags.
enum WeaponFlags : std::uint32_t {
    kFlagNone = 0,
    kFlagStartsOwned = 1u << 0,      // owned from a new game, without a grant
    kFlagDryFire = 1u << 1,          // selectable with no ammo left
    kFlagCustomFire = 1u << 2,       // fires its own shots (its mod's trigger), never the look's
};

// What a mod registers. Copied by the registry; the mod's strings need not outlive the call.
struct WeaponDef {
    // "<mod-id>/<name>": lowercase letters, digits, '-', '_' and '/', at most 63 characters; the
    // part before the first '/' must be the registering mod's id.
    std::string id;
    // Shown to players: 1 to 40 printable ASCII characters.
    std::string name;
    // Up to 240 printable ASCII characters.
    std::string description;
    // A reference the UI resolves (a mod-relative image path, or "" for the presentation's own).
    std::string icon;
    // Opaque to the core: which stock weapon the backend shows and animates for this weapon.
    std::uint32_t presentation = 0;
    // Ammo: max_ammo 0 is endless. starting_ammo is what a grant gives (0..max_ammo).
    std::int32_t max_ammo = 0;
    std::int32_t starting_ammo = 0;
    // Rounds one shot takes (0 = free).
    std::int32_t ammo_per_shot = 1;
    // Seconds between shots, 0 to 60.
    float cooldown_seconds = 0.0f;
    std::uint32_t flags = kFlagNone;

    // ---- experience (since phase 4) ----
    // XP needed for level 2, 3, ...: rising, each above 0. Empty: the weapon has one level.
    std::vector<std::uint32_t> level_xp;
    // Max ammo at each level (empty: max_ammo at every level). Its size is the level count, each
    // above 0; max_ammo must not be 0 (endless) then. A level-up fills the ammo to the new cap.
    std::vector<std::int32_t> level_max_ammo;
    // Opaque presentation for each level (0 or missing: `presentation`), for a look that changes
    // with the level (a backend may show the stock weapon's upgraded version).
    std::vector<std::uint32_t> level_presentation;
    // What a kill is worth to this weapon, times the game's XP for it: 0 to 100.
    float xp_scale = 1.0f;
    // Bolts per round when ammo is bought (0: it can't be bought).
    std::int32_t ammo_price = 0;
    // 0.24.0: bolts to buy the weapon at the vendor's custom page; 0 not sold there.
    std::int32_t price = 0;
    std::int32_t vendor_planet = 0;  // RaC2 level id: sold once it or a later one is visited; 0 from the start
    // 0.69.0: which vendors sell the weapon (its ammo is sold at all of them).
    bool at_megacorp = true;
    bool at_gadgetron = false;
    std::int32_t pickup_ammo = 0;    // 0.56.0: rounds in a crate's ammo pickup; 0 = an eighth of the cap

    // 0.68.0: the page group it shares menu and vendor pages with ("" none; core/page_groups.hpp):
    // up to 24 printable ASCII characters.
    std::string page_group;

    // ---- a model of its own (since phase 4b) ----
    // A mesh the backend shows in place of the presentation's held model ("" for none): a path
    // the backend resolves (RaC2: a .glb in the openrac-weapons mod's folder). The presentation
    // still gives the hand pose, animations and fire.
    std::string model;
    // How the model sits in the hand: uniform scale, offset (game units) and rotation (degrees
    // about x, then y, then z), in the hand's attach frame.
    float model_scale = 1.0f;
    float model_offset[3] = {0.0f, 0.0f, 0.0f};
    float model_rotation[3] = {0.0f, 0.0f, 0.0f};
    // 0.59.0: a model for each level ("" or missing: `model`) and its scale, times model_scale
    // (missing: 1).
    std::vector<std::string> level_model;
    std::vector<float> level_model_scale;

    // 0.60.0: a name for each level ("" or missing: `name`).
    std::vector<std::string> level_name;
    const std::string& name_at(std::size_t level) const {
        return level >= 1 && level <= level_name.size() && !level_name[level - 1].empty() ? level_name[level - 1] : name;
    }

    // The model at a level (1 up) and its scale.
    const std::string& model_at(std::size_t level) const {
        return level >= 1 && level <= level_model.size() && !level_model[level - 1].empty() ? level_model[level - 1] : model;
    }
    float model_scale_at(std::size_t level) const {
        return level >= 1 && level <= level_model_scale.size() ? model_scale * level_model_scale[level - 1] : model_scale;
    }

    // ---- 0.28.0: a model for menus only (the vendor's preview); "" uses `model` ----
    std::string menu_model;
    float menu_model_scale = 1.0f;
    float menu_model_offset[3] = {0.0f, 0.0f, 0.0f};
    float menu_model_rotation[3] = {0.0f, 0.0f, 0.0f};
    float menu_model_centre[3] = {0.0f, 0.0f, 0.0f};  // 0.28.2: the mesh's middle, spun about
    float menu_model_size = 0.0f;  // 0.31.0: its box's diagonal (mesh units), 0 unknown
};

// A weapon's state, kept by the registry per weapon. Nothing here is shared between weapons, so
// two weapons that a backend shows through the same native id still have their own ammo,
// cooldown and availability.
struct WeaponState {
    bool owned = false;
    bool available = true;           // false: owned but not selectable (a lock a mod sets)
    std::int32_t ammo = 0;           // meaningless when the definition's max_ammo is 0
    float cooldown_remaining = 0.0f; // seconds until the next shot
    std::uint32_t shots = 0;         // shots fired this session (diagnostics)
    std::uint32_t xp = 0;            // experience earned by this weapon only (since phase 4)
    std::uint8_t level = 1;          // 1 up, from xp and the definition's level_xp
};

}  // namespace orw
