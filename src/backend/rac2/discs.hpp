// What the custom weapon prototype reads and writes of Going Commando on each disc OpenRAC plays.
//
// Every address is the release's own (openrac_api.version "ntsc" = USA v1.01, "pal" = Europe
// v1.00, "ntsc2" = USA v2.00). Sources, each checked against the others:
//   - rac2-decomp (pinned c1fb0816) names the v1.01 symbols;
//   - OpenRAC port/game/rac2-{pal,ntsc2}/release/release_names.json ("names") maps each v1.01
//     symbol to the release's;
//   - rac2-decomp symbol_addrs/{eu,usa-v2}/symbol_addrs.txt (CONFIRMED rows);
//   - openrac-mods difficulty-mod/src/rac2/discs.h and ammo-max/src/buy_all_rac2.cpp.
// Addresses below 0x1A7C80 (0x1A7D00 on PAL) are resident: the same in every level. Level-program
// data (the record table, the weapons-list mapping table) must be relocated each time it is used.
//
// This header is the only place the prototype keeps version-specific addresses (since 0.46.0
// the menu, wheel, vendor, picture and icon ones too: Disc::Ui).
#pragma once

#include <cstdint>
#include <string_view>

namespace orw::rac2 {

// The number of item ids the per-item arrays hold (0..55). The order list keeps ids in 6 bits.
inline constexpr int kItemCount = 56;
// Bytes in one row of the item record table (g_weaponTable).
inline constexpr std::uint32_t kRecordSize = 0xE0;
// Rows in the record table: 56 base rows (row == item id), then upgrade rows up to 118
// (launcher/core/src/save_edit_rac2.rs ITEMS chains). The save keeps 80 row bytes (chunk 30).
inline constexpr int kRecordRows = 120;

struct Disc {
    // openrac_api.version.
    const char* version;
    // One game tick in seconds (50 Hz PAL, 60 Hz NTSC-U).
    float tick_seconds;

    // ---- resident ----
    // The hero record (D_00189E20): +0x1220 the held moby, +0x1248 the item in hand (s32).
    std::uint32_t hero;
    // What the hero has in hand or on (D_001A7398, save chunk 32): s32[7] by equipment slot
    // (0 hand, 1 boots, 2 head, 3 pack).
    std::uint32_t equip_slots;
    // The quick select's 8 slots (D_001A73B8, save chunk 13): s32 item ids, 0 empty.
    std::uint32_t quick_select;
    // Each item's row in the record table (D_00139568 g_item_slot_to_record, chunk 30): u8.
    std::uint32_t record_row;
    // Ammo by item (D_00139688 g_item_ammo_counts, chunk 9): s32.
    std::uint32_t ammo;
    // Experience by item (D_00139868 g_weaponXp, chunk 40): s32, compared as value >> 5.
    std::uint32_t xp;
    // Weapon mod bits by item (D_001A7A80, chunk 42): u8.
    std::uint32_t mods;
    // An unnamed per-item byte array saved as chunk 45 (D_001A7AB8): u8.
    std::uint32_t chunk45;
    // Owned by item (D_001A7AF8 g_item_owned_flags, chunk 10): u8.
    std::uint32_t owned;
    // "New" mark by item (D_001A7B30, chunk 11): u8.
    std::uint32_t is_new;
    // The weapons list order (D_001A7B68, chunk 12): u8[32], low 6 bits id, 0x40 owned, 0xFF end.
    std::uint32_t order;

    // ---- level program (relocate_data each use) ----
    // The weapons-list mapping table (D_002403C0 g_help_mapping_table): {s32 id, s32 planet}
    // pairs, ended by id -2. level_validate_item_list drops ids that are not in it.
    std::uint32_t mapping_table;

    // ---- 0.46.0 (docs/24 A1): the menus, wheel, vendor, pictures and icons ----
    // Each value is in this release's own numbering (what relocate()/relocate_level() take).
    // Sources: NTSC-U v1.01 = the values tested since Phase 5; PAL and v2.00 = OpenRAC
    // port/game/rac2-{pal,ntsc2}/release/release_names.json and data_moves.tsv ("boot" runs for
    // executable globals, "level:00" for L00), arena offsets and object fields from rac2-decomp
    // src/{pal,us2} (0029CB40 / 0029C648 callers, 00349AB8 / 00348628 grid draws, 003426B8 /
    // 003413A8 editor descriptors, 00349600 / 003481E0 cursor reads), cross-checked with EQS
    // 2.0.2's address profiles. PAL/v2.00 values are unverified in game until the A2 check passes.
    struct Ui {
        // Feature groups switched on for this disc (kUi* below); the A2 check runs where 0.
        std::uint32_t features;
        // Executable globals.
        std::uint32_t game_mode;        // D_001A8BB0: 3 pause menus, 5 vendor
        std::uint32_t arena_ptr;        // D_001A8CFC g_resident_data_base
        std::uint32_t pause_state;      // D_001F2840: +4 open, +20 the page shown
        std::uint32_t weapons_page;     // D_00259D40: the Weapons screen's page
        std::uint32_t editor_page;      // D_0025A058: the Quick Select editor's page
        std::uint32_t weapons_grid;     // D_00259F58: 24 cells of 10 bytes
        std::uint32_t picture_stream;   // D_00259E70: the Weapons screen's picture stream
        std::uint32_t hud_tables;       // D_001B1888: icon tables {header, icons, frames, textures, palettes}
        std::uint32_t hud_pool;         // D_001B1880: HUD pool cursor (+4 its end)
        std::uint32_t vendor_state;     // D_0021F240
        std::uint32_t hud_elements;     // D_00255330: g_hud_elements, 0x90 each (3 = the wheel)
        std::uint32_t no_text;          // D_001A8D28: what GetLocalizedString gives for no text
        std::uint32_t wheel_close;      // D_001B18F8: kWheelCloseFrame
        std::uint32_t wheel_selection;  // D_001B1900: kWheelClosedSelection
        std::uint32_t wheel_count;      // D_001B18D0: radial slot count
        std::uint32_t wheel_pages;      // D_001B18D4: radial pages
        std::uint32_t wheel_page;       // D_001A8D48: radial page index
        std::uint32_t last_held;        // D_001A7A04: the item last held (saved)
        std::uint32_t visited;          // D_001A7BC8: g_map_visited_flags by level
        // Level 0's program (relocate_level(0, ...)).
        std::uint32_t pose_table;       // L00 D_0028D900: g_preview_pose_table, 64 bytes an item
        // Offsets in the resident arena (g_resident_data_base).
        std::uint32_t weapons_obj;      // the Weapons screen's object (item_grid_menu_draw's menu)
        std::uint32_t editor_obj;       // the Quick Select editor's (radial_menu_*)
        std::uint32_t xp_bars;          // the ring's and wheel's 8 XP bars, 0x48 each
        // Fields of the Weapons screen's object.
        std::uint32_t w_icon;           // icon widget
        std::uint32_t w_meter;          // XP meter widget
        std::uint32_t w_panel;          // float* panel position
        std::uint32_t w_cursor;         // s32 column (+4 row)
        // Game functions by this build's name.
        const char* fn_menu_sound;      // func_002E5E58 snd_play_from_global_bank
        const char* fn_meter_set;       // func_00336B98 meter_set_value
        const char* fn_hud_alloc;       // func_0028B2B8 hud_alloc_mem
        const char* fn_euler_basis;     // func_002833F0 euler_rotation_basis
        const char* fn_text_by_id;      // func_00288FB8 GetLocalizedString
        const char* fn_moby_sound;      // func_002E5CF8 PlayMobySound (sound, bank, moby)
    } ui;
};

// Feature groups (Disc::Ui::features), switched on per disc as each passes on it (docs/24 A3).
inline constexpr std::uint32_t kUiWheel = 1;     // quick select slots per weapon, wheel names/colours/XP
inline constexpr std::uint32_t kUiPages = 2;     // Weapons screen and editor page 2
inline constexpr std::uint32_t kUiPictures = 4;  // weapon pictures on the Weapons screen
inline constexpr std::uint32_t kUiVendor = 8;    // vendor entries, preview, ammo
inline constexpr std::uint32_t kUiIcons = 16;    // framework-owned icons
inline constexpr std::uint32_t kUiAll = 31;
// The editor object's fields (same on all three releases: radial_menu_draw_info_left).
namespace editor {
inline constexpr std::uint32_t kRing = 0x7CC;      // s32 ring slot index
inline constexpr std::uint32_t kSprite = 0x7D0;    // grid icon sprite
inline constexpr std::uint32_t kPanel = 0x80C;     // float* panel position
inline constexpr std::uint32_t kCursor = 0x814;    // s32 column (+4 row)
inline constexpr std::uint32_t kGridSide = 0x81C;  // 0 the big grid, 1 the gadget grid
inline constexpr std::uint32_t kSelected = 0x820;  // s32 item under the cursor
inline constexpr std::uint32_t kMeter = 0x260;     // grid XP meter
}  // namespace editor

inline constexpr std::uint32_t kHeroItemInHand = 0x1248;
inline constexpr std::uint32_t kHeroHeldMoby = 0x1220;

inline constexpr Disc kDiscs[] = {
    // USA v1.01
    {"ntsc", 1.0f / 60.0f,
     0x00189E20u, 0x001A7398u, 0x001A73B8u,
     0x00139568u, 0x00139688u, 0x00139868u,
     0x001A7A80u, 0x001A7AB8u, 0x001A7AF8u, 0x001A7B30u, 0x001A7B68u,
     0x002403C0u,
     {kUiAll,
      0x001A8BB0u, 0x001A8CFCu, 0x001F2840u, 0x00259D40u, 0x0025A058u, 0x00259F58u, 0x00259E70u,
      0x001B1888u, 0x001B1880u, 0x0021F240u, 0x00255330u, 0x001A8D28u,
      0x001B18F8u, 0x001B1900u, 0x001B18D0u, 0x001B18D4u, 0x001A8D48u, 0x001A7A04u, 0x001A7BC8u,
      0x0028D900u,
      0x39590u, 0x3A388u, 0x36F28u,
      0x378u, 0x1C8u, 0x498u, 0x4FCu,
      "func_002E5E58", "func_00336B98", "func_0028B2B8", "func_002833F0", "func_00288FB8", "func_002E5CF8"}},
    // Europe v1.00
    {"pal", 1.0f / 50.0f,
     0x00189EA0u, 0x001A7418u, 0x001A7438u,
     0x001395E8u, 0x00139708u, 0x001398E8u,
     0x001A7B08u, 0x001A7B40u, 0x001A7B80u, 0x001A7BB8u, 0x001A7BF0u,
     0x002403C0u,
     {kUiWheel | kUiPages | kUiPictures | kUiVendor | kUiIcons,  // docs/24 A3: groups on one at a time (0.47.0 wheel, 0.49.0 pages, 0.50.0 pictures, 0.51.0 vendor, 0.52.0 icons)
      0x001A8C60u, 0x001A8DACu, 0x001F2840u, 0x00259D40u, 0x0025A058u, 0x00259F58u, 0x00259E70u,
      0x001B1888u, 0x001B1880u, 0x0021F240u, 0x00255330u, 0x001A8DD8u,
      0x001B18F8u, 0x001B1900u, 0x001B18D0u, 0x001B18D4u, 0x001A8DF8u, 0x001A7A8Cu, 0x001A7C50u,
      0x0028D680u,
      0x39620u, 0x3A570u, 0x36F28u,
      0x3C8u, 0x1C8u, 0x4E8u, 0x574u,
      "func_002E6C28", "func_003388F0", "func_0028BC80", "func_00283CB0", "func_002898E8", "func_002E6AC8"}},
    // USA v2.00 (Greatest Hits)
    {"ntsc2", 1.0f / 60.0f,
     0x00189E20u, 0x001A7398u, 0x001A73B8u,
     0x00139568u, 0x00139688u, 0x00139868u,
     0x001A7A88u, 0x001A7AC0u, 0x001A7B00u, 0x001A7B38u, 0x001A7B70u,
     0x00240340u,
     {kUiWheel | kUiPages | kUiPictures | kUiVendor | kUiIcons,  // docs/24 A3 (0.47.0 wheel, 0.49.0 pages, 0.50.0 pictures, 0.51.0 vendor, 0.52.0 icons)
      0x001A8BB0u, 0x001A8D04u, 0x001F27C0u, 0x00259D20u, 0x0025A038u, 0x00259F38u, 0x00259E50u,
      0x001B1808u, 0x001B1800u, 0x0021F1C0u, 0x002552B0u, 0x001A8D28u,
      0x001B1878u, 0x001B1880u, 0x001B1858u, 0x001B185Cu, 0x001A8D48u, 0x001A7A0Cu, 0x001A7BD0u,
      0x0028D8C0u,
      0x39620u, 0x3A4C0u, 0x36F28u,
      0x318u, 0x1C8u, 0x438u, 0x4C4u,
      "func_002E6C90", "func_00337A40", "func_0028BCF8", "func_00283DA0", "func_002899F8", "func_002E6B30"}},
};

// 0.46.0: the disc being played (set once at load by the mod; NTSC-U v1.01 until then), for the
// menu code that has no backend at hand.
inline const Disc* g_current_disc = &kDiscs[0];
inline const Disc::Ui& ui() { return g_current_disc->ui; }
inline bool ui_on(std::uint32_t group) { return (g_current_disc->ui.features & group) != 0; }

// The disc of openrac_api.version, or null for one the prototype does not know.
inline const Disc* find_disc(std::string_view version) {
    for (const Disc& d : kDiscs) {
        if (version == d.version) return &d;
    }
    return nullptr;
}

// Item record fields the prototype reads (all releases; port/game/rac2/README.md: same layout).
namespace record {
inline constexpr std::uint32_t kExists = 0x00;      // s32, non-zero for a real item
inline constexpr std::uint32_t kVersion = 0x04;     // u8, 0..3 (V1..V4)
inline constexpr std::uint32_t kEquipSlot = 0x0C;   // s32, equipment slot (0 hand, 1 boots, ...)
inline constexpr std::uint32_t kClass = 0x14;       // held moby class
inline constexpr std::uint32_t kIcon = 0x3C;        // HUD icon id (0 or 0xEA7E: none)
inline constexpr std::uint32_t kText = 0x42;        // s16 text id
inline constexpr std::uint32_t kName = 0x48;       // s16 name text id (the wheel's, decomp weapon_wheel_draw)
inline constexpr std::uint32_t kNext = 0x4A;        // s16 next version row
inline constexpr std::uint32_t kPrev = 0x4C;        // s16 previous version row
inline constexpr std::uint32_t kShotSpeed = 0x50;   // f32
inline constexpr std::uint32_t kShotsPerSec = 0x54; // f32
inline constexpr std::uint32_t kXpStep = 0x6C;      // s32, compared with xp >> 5
inline constexpr std::uint32_t kDamage = 0x70;      // f32
inline constexpr std::uint32_t kPrice = 0x80;       // s32 bolts
inline constexpr std::uint32_t kAmmoPrice = 0x88;   // u16
inline constexpr std::uint32_t kAmmoMax = 0x8E;     // u16
inline constexpr std::uint32_t kAmmoStart = 0x92;   // u16, ammo given with the item
}  // namespace record

}  // namespace orw::rac2
