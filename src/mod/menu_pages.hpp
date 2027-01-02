// Phase 5 step 5b: a page of custom weapons on the pause menu's Weapons screen (docs/18).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Weapons screen draws a fixed grid of 24 cells (relocated 0x259F58 on NTSC-U v1.01; 10 bytes
// a cell: icon u32 at +0, item id u16 at +6; 4 columns by 6 rows). R2 there shows page 2: one cell
// per owned custom weapon, each item 33 with that weapon's own icon. L2, or leaving the screen,
// puts the stock cells back. Cross on a custom cell is kept from the game (it would equip 33 with
// whatever row is bound) and the weapon is put in hand once play resumes, through the framework.
// 0.16.0: the game draws a cell from its id's row (item_grid_menu_draw), so every id-33 cell looked
// like the bound weapon. Page 2's cells are now id 0 (drawn empty) and the framework draws each
// weapon's icon over its cell with the overlay, from the icon's own pixels in the game's icon
// tables (relocated 0x1B1888, the layout RACRL's icons.h writes), plus the page hint and the
// highlighted weapon's name.
// 0.21.0 (5c): the Quick Select editor shows the same grid (same table, its own cursor at ed
// +0x814/+0x818, ring slot ed +0x7CC, panel *(ed +0x80C)), so R2/L2 work there too. Cross on a
// custom cell is kept from the game (its AddMenuItemToRing refuses item 0) and the framework puts
// the weapon in the ring slot itself (ProxyBackend::assign_quick), then moves the ring slot on as
// the game does. Square (clear) and L1/R1 (ring slot) stay the game's. L3/R3 are left free for
// ring pages later.
// Facts from the 5a probe (18 Dec); the approach is RACRL's grid.h, written anew (no code copied).
#pragma once
#include "weapon_picture.hpp"
#include "icon_store.hpp"
#include <openrac/mod.hpp>

#include "core/page_groups.hpp"
#include "core/registry.hpp"
#include "backend/rac2/proxy_backend.hpp"
#include "backend/rac2/discs.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace menu_pages {

constexpr std::uint16_t kL2 = 0x0100, kR2 = 0x0200, kCross = 0x4000;
constexpr int kCells = 24, kCellSize = 10, kColumns = 4;
// The stock grid's items, in order (probe, NTSC-U v1.01): the page is only swapped over this.
constexpr std::array<std::uint16_t, kCells> kStock = {30, 42, 22, 24, 23, 41, 26, 45, 31, 29, 37, 27,
                                                      28, 25, 32, 16, 18, 12, 53, 14, 17, 43, 44, 9};

// What the overlay draws, copied each tick (the overlay may run on another thread).
struct Snapshot {
    bool weapons = false;      // a grid screen is open (Weapons or the Quick Select editor)
    bool editor = false;       // it is the editor
    bool page2 = false;        // a page of custom weapons shows
    int page = 1, pages = 1;   // 0.65.0: the page shown and how many there are (1: no custom weapon)
    std::string group;         // 0.68.0: the shown page's group, "" for none
    float px = 0, py = 0;      // the panel's position (menu +0x498)
    float base_x = 0, base_y = 0;  // the first cell's icon from the panel (measured)
    std::array<int, kCells> image{};  // page 2: each cell's overlay picture, 0 none
    std::string name;          // the highlighted custom weapon
    std::string prev = "L2", next = "R2";  // 0.53.1: the page buttons as the player's device names them
    int cursor = -1;           // page 2: the highlighted cell
    std::array<int, kCells> ammo{}, max_ammo{};  // page 2: each cell's (max 0: endless or none)
    std::array<float, kCells> xp{};  // page 2: each cell's progress to its next level, 0 to 1
    std::array<int, kCells> level{}, top{};  // page 2: each cell's level (1 up) and its last level
    int active = -1;           // page 2: the cell of the weapon in hand (or just picked)
    int highlight = 0;         // the highlighted cell's bright outline (overlay picture)
    bool native = false;       // 0.35.0: the game draws page 2's icons and XP bars itself
    bool vendor = false;       // 0.66.0: the vendor is open instead; `page` and `pages` are its own
    bool native_lit = false;   // 0.36.0: and lights the active cell itself (33 in hand)
};

struct Pages {
    std::mutex lock;
    std::atomic<bool> label_claimed{false};  // 0.63.0: another mod draws the page line (service.h)
    bool name_levels = true;                 // setting name_levels
    Snapshot snap;
    float off_x = 0.0f, off_y = 0.0f, size = 28.0f;  // settings page_icon_x/y/size: a nudge
    float text_x = 0.0f, text_y = 0.0f;              // settings page_text_x/y: name and ammo nudge
    float editor_x = 0.0f, editor_y = 0.0f;          // settings editor_page_x/y: the editor's nudge (0.21.0)
    enum Screen { kNone, kWeapons, kEditor };
    Screen shown_on = kNone;             // the screen page 2 is shown on
    bool editor_logged = false;
    // 0.66.0: the vendor's page and page count while it is open (main.cpp), for the same page line.
    std::function<bool(int*, int*, std::string*)> vendor_page;
    std::function<void(int)> beep;  // the game's menu sound (main.cpp): 4 chosen, 5 refused
    int highlight = 0;  // 0 not made yet, -1 failed
    // 0.16.1: the cell icon's offset from the panel, measured: item_grid_menu_draw leaves the icon
    // widget (menu +0x378, its first field) where it drew the last owned cell, at panel + base +
    // (53.5 col, 47 row), so base = widget - panel - that. Taken while page 1 is drawn.
    bool measured = false;
    float base_x = 0, base_y = 0;
    std::map<std::uint32_t, int> images;                // icon key -> overlay picture (-1 failed)
    bool dumped = false;
    std::function<void(const std::string&)> log;
    bool on = false;                     // a page of custom weapons is shown
    int page = 1;                        // 0.65.0: which one (2 the first; 1 the game's own)
    std::string group;                   // 0.68.0: its group, "" for none
    std::uint32_t grid = 0;              // where it was written
    std::array<std::uint8_t, kCells * kCellSize> stock{};
    std::array<orw::Handle, kCells> cell{};  // page 2: each cell's weapon
    std::uint16_t last = 0xFFFF;         // pad, active low
    std::uint16_t pressed = 0;
    orw::Handle pick = orw::kNoWeapon;   // chosen on page 2, put in hand when play resumes
    int last_cursor = -1;

    static bool valid(std::uint32_t a) { return a >= 0x100000 && a < 0x1FFFF00; }

    // The Weapons screen is open (mode 3, its pause page): the grid's address, else 0.
    static std::uint32_t weapons_grid(openrac::Mod& mod, std::uint32_t* inv) {
        const auto mem = mod.memory();
        const auto& u = orw::rac2::ui();
        const std::uint32_t mode = mod.relocate(u.game_mode), pause = mod.relocate(u.pause_state);
        const std::uint32_t arena_at = mod.relocate(u.arena_ptr);
        if (!valid(mode) || !valid(pause) || !valid(arena_at)) return 0;
        if (mem.read<std::int32_t>(mode) != 3 || mem.read<std::int32_t>(pause + 4) <= 0) return 0;
        if (mem.read<std::uint32_t>(pause + 20) != mod.relocate(u.weapons_page)) return 0;
        const std::uint32_t arena = mem.read<std::uint32_t>(arena_at);
        const std::uint32_t grid = mod.relocate(u.weapons_grid);
        if (!valid(arena) || !valid(grid)) return 0;
        *inv = arena + u.weapons_obj;
        return grid;
    }

    // 0.21.0: either grid screen: the grid's address, else 0. `menu` is the screen's object (inv
    // or ed). In the editor the grid only takes the cursor while ed +0x81C is 0 (1 is the small
    // gadget grid).
    static std::uint32_t find_grid(openrac::Mod& mod, Screen* screen, std::uint32_t* menu) {
        *screen = kNone;
        const auto mem = mod.memory();
        const auto& u = orw::rac2::ui();
        const std::uint32_t mode = mod.relocate(u.game_mode), pause = mod.relocate(u.pause_state);
        const std::uint32_t arena_at = mod.relocate(u.arena_ptr);
        if (!valid(mode) || !valid(pause) || !valid(arena_at)) return 0;
        if (mem.read<std::int32_t>(mode) != 3 || mem.read<std::int32_t>(pause + 4) <= 0) return 0;
        const std::uint32_t page = mem.read<std::uint32_t>(pause + 20);
        const std::uint32_t arena = mem.read<std::uint32_t>(arena_at);
        const std::uint32_t grid = mod.relocate(u.weapons_grid);
        if (!valid(arena) || !valid(grid)) return 0;
        if (page == mod.relocate(u.weapons_page)) {
            *screen = kWeapons;
            *menu = arena + u.weapons_obj;
        } else if (page == mod.relocate(u.editor_page)) {
            *screen = kEditor;
            *menu = arena + u.editor_obj;
        } else {
            return 0;
        }
        return grid;
    }
    // The cursor's cell, -1 when not on the big grid.
    static int cursor_cell(openrac::Mod& mod, Screen screen, std::uint32_t menu) {
        const auto mem = mod.memory();
        int x = -1, y = -1;
        namespace ed = orw::rac2::editor;
        if (screen == kWeapons) {
            x = mem.read<std::int32_t>(menu + orw::rac2::ui().w_cursor);
            y = mem.read<std::int32_t>(menu + orw::rac2::ui().w_cursor + 4);
        } else if (screen == kEditor) {
            if (mem.read<std::int32_t>(menu + ed::kGridSide) != 0) return -1;
            x = mem.read<std::int32_t>(menu + ed::kCursor);
            y = mem.read<std::int32_t>(menu + ed::kCursor + 4);
        }
        const int index = x >= 0 && x < kColumns && y >= 0 ? x + kColumns * y : -1;
        return index < kCells ? index : -1;
    }
    // The panel the grid is drawn from (Weapons: inv +0x498, editor: ed +0x80C).
    static std::uint32_t panel_of(openrac::Mod& mod, Screen screen, std::uint32_t menu) {
        if (screen == kNone) return 0;
        return mod.memory().read<std::uint32_t>(menu + (screen == kWeapons ? orw::rac2::ui().w_panel : orw::rac2::editor::kPanel));
    }

    // Pad callback (before the game reads it): note presses, and keep Cross on a custom cell from
    // the game. Returns the buttons to give the game.
    std::uint16_t pad(openrac::Mod& mod, std::uint16_t buttons) {
        const std::uint16_t down = static_cast<std::uint16_t>(~buttons);
        pressed |= static_cast<std::uint16_t>(down & last);
        last = buttons;
        if (!on) return buttons;
        Screen screen = kNone;
        std::uint32_t menu = 0;
        if (find_grid(mod, &screen, &menu) != grid || screen != shown_on) return buttons;
        if (cursor_cell(mod, screen, menu) < 0) return buttons;  // the editor's gadget grid
        if (down & kCross) return static_cast<std::uint16_t>(buttons | kCross);
        return buttons;
    }

    void restore(openrac::Mod& mod, const char* why) {
        if (!on) return;
        on = false;
        page = 1;
        group.clear();
        if (exists_marked) {
            exists_marked = false;
            if (mark_exists) mark_exists(false);
        }
        unswap(mod);
        if (native_live) {
            native_live = false;
            if (native_undo) native_undo();
        }
        shown_on = kNone;
        if (valid(grid)) {
            const auto mem = mod.memory();
            for (int i = 0; i < kCells * kCellSize; ++i) mem.write<std::uint8_t>(grid + static_cast<std::uint32_t>(i), stock[i]);
        }
        log(std::string("weapons page 1 back (") + why + ")");
        if (unbind_menu) unbind_menu();  // 0.52.7
    }

    // 0.33.0 probe (setting colors_probe_cells33, off by default): on the Weapons screen only,
    // page 2's weapon cells hold id 33 instead of 0, so the game draws them (row 33's look, under
    // the overlay) and calls Item_Colors for each; colors_probe.hpp logs where. Remove with it.
    bool probe_cells33 = false;
    // 0.35.0 (docs/21 step 1, setting native_pages): on the Weapons screen page 2's cells hold 33
    // and the game draws them; Item_Colors (native_colors below) gives each cell its own weapon's
    // icon, colours and XP bar before the game draws it. The overlay then draws only the outline
    // of the weapon in hand, the name and the ammo text there. 0.44.0: the Quick Select editor's
    // page 2 too (DrawItemGrid, with row 33 marked existing while it shows).
    bool native = true;
    bool native_live = false;                // row 33 / ammo sync changed for the page (undo below)
    std::uint32_t saved_6c = 0;              // row 33's XP-to-next-level word
    std::function<void()> native_undo;       // set by native_colors: puts row 33 and the ammo sync back
    using MeterSet = void (*)(std::int32_t, std::int32_t);
    MeterSet meter_set = nullptr;
    bool meter_tried = false;
    // 0.36.0 (docs/21 step 2): row 33's ammo words while page 2 shows (+0x88 uses ammo, +0x8E
    // max ammo), set per cell in the draw and for the cursor's weapon each tick.
    std::uint32_t saved_88 = 0, saved_8c = 0;
    // 0.36.0 highlight: the grid lights every cell whose id is the item in hand, so with 33 in
    // hand every custom cell lit. While a cell is drawn (Item_Colors), a custom cell that is not
    // the active one gets a stand-in id the game does not light: an unowned item with no "new"
    // flags whose empty-ammo test gives the same answer (0.68.1: with every weapon owned, one of
    // those: stand_in below). The ids are put back at the next
    // Item_Colors call and each tick (cells already drawn by then; the menu's update reads only
    // in the next frame).
    std::array<std::pair<std::uint32_t, std::uint16_t>, kCells> swapped{};
    int swapped_n = 0;
    // 0.36.1: what was changed of the stand-in while a cell is drawn, put back with the ids: its
    // ammo (red backdrop or not) and, 0.68.1, its XP-to-next-level word (0 would fill the XP bar).
    int stand_in_id = -1;
    std::int32_t stand_in_ammo = 0;
    bool stand_in_ammo_set = false;
    std::uint32_t stand_in_6c = 0;
    bool stand_in_6c_set = false;
    std::function<void(int, std::int32_t)> set_item_ammo;
    std::function<void(int, std::uint32_t, std::uint32_t)> set_item_row_u32;
    // 0.39.0 (docs/22): each weapon's own picture (null: none), 0.61.0 at its level. Set by main.cpp;
    // it stays where it is for as long as the mod runs.
    std::function<const weapon_picture::Picture*(orw::Handle)> picture_of;
    int painted_slot = -1;                  // the stream buffer holding our picture (0 or 1)
    std::uint32_t painted_buffer = 0;
    orw::Handle painted = orw::kNoWeapon;
    const weapon_picture::Picture* painted_picture = nullptr;
    // 0.39.1: the stock picture's see-through texels are kept see-through in ours (its frame
    // shape). The port's sharper pictures are keyed by the painted colours, so each picture gets a
    // page per mask it is painted with (pages are sent before painting).
    struct SharpKey { const weapon_picture::Picture* picture; std::uint64_t mask; bool operator<(const SharpKey& o) const { return picture != o.picture ? std::less<>()(picture, o.picture) : mask < o.mask; } };
    std::map<SharpKey, std::vector<std::uint8_t>> sharp_rgb;  // painted colours per (picture, mask)
    // 0.65.0: the pictures last painted, oldest first. The port takes 64 MB of sharper pictures from a
    // mod in one call and one is 3 MB, so an old one goes (and is given again when it is next painted).
    static constexpr std::size_t kSharpPictures = 12;
    std::vector<SharpKey> sharp_order;
    std::vector<std::uint8_t> painting;                      // scratch: the texels to paint
    std::map<std::int32_t, std::vector<std::uint8_t>> stock_clear;  // stock picture index -> its see-through texels
    // 0.42.0: the icon stand-ins' pages (icon_store), sent in the same call: sharp_cells replaces
    // all of this mod's pages at once. Set by main.cpp.
    std::function<void(std::vector<icon_store::Store::SharpPage>&)> extra_sharp;
    bool send_sharp(openrac::Mod& mod) {
        if (!mod.has_sharp_cells()) return false;
        // The icons first: without its page a stand-in shows as noise, a weapon picture only less sharp.
        std::vector<icon_store::Store::SharpPage> all;
        if (extra_sharp) extra_sharp(all);
        for (auto& [k, rgb] : sharp_rgb) {
            icon_store::Store::SharpPage pg{};
            pg.cell.size = sizeof pg.cell;
            pg.cell.w = weapon_picture::kSize;
            pg.cell.h = weapon_picture::kSize;
            pg.cell.rgb = rgb.data();
            pg.cell.sharp = k.picture->sharp.data();
            pg.size = weapon_picture::kSize;
            pg.scale = weapon_picture::kScale;
            all.push_back(pg);
        }
        if (all.size() > 64) all.resize(64);
        std::vector<openrac_sharp_cell> cells(all.size());
        std::vector<openrac_sharp_page> pages(all.size());
        for (std::size_t i = 0; i < all.size(); ++i) {
            cells[i] = all[i].cell;
            pages[i].size = sizeof pages[i];
            pages[i].width = all[i].size;
            pages[i].height = all[i].size;
            pages[i].scale = all[i].scale;
            pages[i].cells = &cells[i];
            pages[i].count = 1;
        }
        return mod.sharp_cells(pages.data(), static_cast<int>(pages.size()));
    }
    static std::uint32_t picture_stream() { return orw::rac2::ui().picture_stream; }  // the Weapons screen's
    // The stream's buffer we painted gets index -1, so the game reads its own picture again.
    void unpaint(openrac::Mod& mod, const char* why) {
        if (painted_slot < 0) return;
        const auto mem = mod.memory();
        const std::uint32_t s = mod.relocate(picture_stream());
        if (valid(s) && mem.read<std::uint32_t>(s + 0x48 + 4 * static_cast<std::uint32_t>(painted_slot)) == painted_buffer)
            mem.write<std::int32_t>(s + 0x50 + 4 * static_cast<std::uint32_t>(painted_slot), -1);
        log(std::string("weapons page 2: picture given back (") + why + ")");
        painted_slot = -1;
        painted_buffer = 0;
        painted = orw::kNoWeapon;
        painted_picture = nullptr;
    }
    void tick_picture(openrac::Mod& mod) {
        const orw::Handle h = (on && shown_on == kWeapons && last_cursor >= 0 && last_cursor < kCells) ? cell[last_cursor] : orw::kNoWeapon;
        const weapon_picture::Picture* pic = (h != orw::kNoWeapon && picture_of) ? picture_of(h) : nullptr;
        if (pic == nullptr) {
            unpaint(mod, h == orw::kNoWeapon ? "no custom weapon" : "no picture");
            return;
        }
        const auto mem = mod.memory();
        const std::uint32_t s = mod.relocate(picture_stream());
        if (!valid(s)) return;
        const std::int32_t state = mem.read<std::int32_t>(s + 0x44);
        if (state != 2 && state != 4) return;  // reading or idle: wait
        const int slot = state == 2 ? 0 : 1;
        const std::uint32_t buf = mem.read<std::uint32_t>(s + 0x48 + 4 * static_cast<std::uint32_t>(slot));
        const std::int32_t loaded = mem.read<std::int32_t>(s + 0x50 + 4 * static_cast<std::uint32_t>(slot));
        const std::int32_t wanted = mem.read<std::int32_t>(s + 0x58);
        if (!valid(buf) || loaded != wanted || loaded < 0) return;
        if (painted_slot == slot && painted_buffer == buf && painted == h && painted_picture == pic) return;
        if (mem.read<std::int32_t>(buf + 8) != weapon_picture::kSize || mem.read<std::int32_t>(buf + 0xC) != weapon_picture::kSize) {
            if (painted != h) log("weapons page 2: the game's picture is not 256 by 256; left as it is");
            painted = h;
            return;
        }
        if (painted_slot >= 0 && painted_slot != slot) unpaint(mod, "the game showed its other buffer");
        // The stock picture's see-through texels (alpha under a quarter) stay see-through. 0.39.2:
        // read only from a buffer that still holds the game's picture (once we painted it, it holds
        // ours: 0.39.1 then copied the last weapon's see-through edges onto the next); kept per
        // stock picture index for repaints.
        const std::size_t n = pic->pixels.size();
        const bool ours = painted_slot == slot && painted_buffer == buf;
        auto found = stock_clear.find(loaded);
        if (!ours) {
            std::array<std::uint8_t, 256> stock_alpha{};
            for (int i = 0; i < 256; ++i)
                stock_alpha[static_cast<std::size_t>(i)] =
                    static_cast<std::uint8_t>(mem.read<std::uint32_t>(buf + 0x20 + 4 * static_cast<std::uint32_t>(weapon_picture::csm1(i))) >> 24);
            std::vector<std::uint8_t> clear(n);
            for (std::size_t i = 0; i < n; ++i)
                clear[i] = stock_alpha[mem.read<std::uint8_t>(buf + 0x420 + static_cast<std::uint32_t>(i))] < 0x20 ? 1 : 0;
            found = stock_clear.insert_or_assign(loaded, std::move(clear)).first;
        }
        painting.resize(n);
        std::uint64_t mask = 1469598103934665603ull;
        std::size_t hidden = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const bool clear = found != stock_clear.end() && found->second[i] != 0;
            painting[i] = clear ? weapon_picture::kClear : pic->pixels[i];
            if (clear) {
                ++hidden;
                mask = (mask ^ i) * 1099511628211ull;
            }
        }
        const SharpKey key{pic, mask};
        if (sharp_rgb.find(key) == sharp_rgb.end()) {
            std::vector<std::uint8_t> rgb(n * 3);
            for (std::size_t i = 0; i < n; ++i) {
                const std::uint32_t c = pic->palette[painting[i]];
                rgb[i * 3] = static_cast<std::uint8_t>(c & 0xFF);
                rgb[i * 3 + 1] = static_cast<std::uint8_t>((c >> 8) & 0xFF);
                rgb[i * 3 + 2] = static_cast<std::uint8_t>((c >> 16) & 0xFF);
            }
            sharp_rgb[key] = std::move(rgb);
            sharp_order.push_back(key);
            if (sharp_order.size() > kSharpPictures) {
                sharp_rgb.erase(sharp_order.front());
                sharp_order.erase(sharp_order.begin());
            }
            const bool sent = send_sharp(mod);
            log("weapons page 2: picture of " + std::to_string(h) + " keeps " + std::to_string(hidden) +
                " see-through texels of the game's; sharper picture " + (sent ? "given to the port" : "not available"));
        }
        for (int i = 0; i < 256; ++i)
            mem.write<std::uint32_t>(buf + 0x20 + 4 * static_cast<std::uint32_t>(weapon_picture::csm1(i)), pic->palette[static_cast<std::size_t>(i)]);
        for (std::size_t i = 0; i < n; ++i) mem.write<std::uint8_t>(buf + 0x420 + static_cast<std::uint32_t>(i), painting[i]);
        painted_slot = slot;
        painted_buffer = buf;
        painted = h;
        painted_picture = pic;
        log("weapons page 2: picture of " + std::to_string(h) + " painted into buffer " + std::to_string(slot) +
            " (in place of picture " + std::to_string(loaded) + ")");
    }
    // Port text slot writer (vendor_native's), for row 33's name on page 2. Set by main.cpp.
    std::function<std::int32_t(int, const std::string&)> slot_text;
    void unswap(openrac::Mod& mod) {
        if (swapped_n == 0) return;
        const auto mem = mod.memory();
        for (int i = 0; i < swapped_n; ++i) mem.write<std::uint16_t>(swapped[i].first, swapped[i].second);
        swapped_n = 0;
        if (stand_in_ammo_set) set_item_ammo(stand_in_id, stand_in_ammo);
        if (stand_in_6c_set) set_item_row_u32(stand_in_id, 0x6C, stand_in_6c);
        stand_in_ammo_set = stand_in_6c_set = false;
    }
    // The weapon the game should light: picked on page 2, else in hand; kNoWeapon if 33 isn't held
    // (then the game lights none of page 2 and the overlay draws the outline).
    orw::Handle native_active(const orw::rac2::ProxyBackend& backend) const {
        const orw::Handle held = backend.in_hand();
        if (held == orw::kNoWeapon && backend.hand_item() != 33) return orw::kNoWeapon;
        if (pick != orw::kNoWeapon) return pick;
        return held != orw::kNoWeapon ? held : backend.pending();  // 0.63.1: 33 in hand, not bound yet
    }
    // Uses-ammo word for h: the look's, or 0 for a weapon without ammo.
    std::uint32_t uses_ammo_word(const orw::Registry& registry, orw::Handle h) const {
        return registry.max_ammo(h) > 0 ? saved_88 : (saved_88 & 0xFFFF0000u);
    }
    // Text_ById, after the original: row 33's name is the cursor weapon's on page 2. 0.44.0: the
    // editor's grid names the selected cell with GetLocalizedString (the same function) of the
    // row's word at +0x08, the Weapons screen with its u16 at +0x48.
    std::int32_t text(const orw::Registry& registry, const orw::rac2::ProxyBackend& backend, std::int32_t id, std::int32_t got) {
        if (!native_live || !on || shown_on == kNone || !slot_text) return got;
        if (last_cursor < 0 || last_cursor >= kCells || cell[last_cursor] == orw::kNoWeapon) return got;
        const bool name = shown_on == kWeapons ? id == static_cast<std::int16_t>(backend.proxy_row_u32(0x48) & 0xFFFF)
                                               : id == static_cast<std::int32_t>(backend.proxy_row_u32(0x08));
        if (!name) return got;
        const std::int32_t at = slot_text(2, name_levels ? registry.name_with_level(cell[last_cursor]) : registry.name(cell[last_cursor]));
        return at != 0 ? at : got;
    }
    // 0.34.0 probe, 0.44.0 native editor: in the editor the grid (DrawItemGrid) calls Item_Colors
    // only for a row that exists (+0x00), so row 33 is marked existing while the editor shows page 2
    // natively and put back when page 2 closes. Set by main.cpp (true: mark, false: put back).
    std::function<void(bool)> mark_exists;
    std::function<void(orw::Handle)> bind_for_menu;  // 0.52.7, set by main.cpp
    std::function<void()> unbind_menu;
    bool exists_marked = false;
    bool show(openrac::Mod& mod, const orw::Registry& registry, const orw::rac2::ProxyBackend& backend, Screen screen) {
        const auto mem = mod.memory();
        // Only over the stock grid as the probe saw it.
        for (int j = 0; j < kCells; ++j)
            if (mem.read<std::uint16_t>(grid + kCellSize * j + 6) != kStock[j]) {
                log("weapons page 2 refused: cell " + std::to_string(j) + " is not the stock grid's");
                return false;
            }
        measure(mod);
        const std::vector<CustomPage> list = custom_pages(registry);
        if (list.empty()) {
            log("weapons page 2: no custom weapons owned");
            return false;
        }
        for (int i = 0; i < kCells * kCellSize; ++i) stock[i] = mem.read<std::uint8_t>(grid + static_cast<std::uint32_t>(i));
        // 0.52.7: row 33 must be owned for the grid to draw its cells (PAL run: a weapon bought at
        // the vendor, nothing bound, page 2 empty until it was equipped).
        if (native && bind_for_menu) bind_for_menu(list.front().weapons.front());
        on = true;
        fill(mod, registry, list, 2);
        if ((probe_cells33 || native) && screen == kEditor && mark_exists) {
            mark_exists(true);
            exists_marked = true;
        }
        return true;
    }

    // 0.65.0: the pages after the game's own: the owned custom weapons, 24 a page, as many pages as
    // they need. 0.68.0: by page group, otherwise in the order they were registered.
    struct CustomPage {
        std::string group;
        std::vector<orw::Handle> weapons;
    };
    static std::vector<CustomPage> custom_pages(const orw::Registry& registry) {
        std::vector<orw::Handle> list;
        std::vector<std::string_view> groups;
        for (orw::Handle h = 1; h <= registry.size(); ++h)
            if (registry.state(h)->owned && registry.state(h)->available) {
                list.push_back(h);
                groups.push_back(registry.def(h)->page_group);
            }
        std::vector<CustomPage> pages;
        for (const orw::GroupPage& p : orw::pages_by_group(groups, registry.page_groups(), kCells)) {
            pages.push_back({p.group, {}});
            for (const std::size_t i : p.items) pages.back().weapons.push_back(list[i]);
        }
        return pages;
    }

    // 0.65.0: puts page `to` (2 the first) of `list` in the grid's cells. The grid is ours already
    // (`on`), so turning between custom pages leaves row 33 and the rest as they are.
    void fill(openrac::Mod& mod, const orw::Registry& registry, const std::vector<CustomPage>& list, int to) {
        const auto mem = mod.memory();
        const CustomPage& shown = list[static_cast<std::size_t>(to - 2)];
        std::string names;
        for (int j = 0; j < kCells; ++j) {
            const std::uint32_t at = grid + static_cast<std::uint32_t>(kCellSize * j);
            const auto i = static_cast<std::size_t>(j);
            const orw::Handle h = i < shown.weapons.size() ? shown.weapons[i] : orw::kNoWeapon;
            cell[static_cast<std::size_t>(j)] = h;
            mem.write<std::uint32_t>(at, 0u);
            const bool by_game = (probe_cells33 || native) && h != orw::kNoWeapon;
            mem.write<std::uint16_t>(at + 6, by_game ? 33 : 0);  // 0: drawn empty, the overlay draws the weapon
            if (h) names += (names.empty() ? "" : ", ") + registry.def(h)->id;
        }
        page = to;
        group = shown.group;
        last_cursor = -1;
        log("weapons page " + std::to_string(page) + " of " + std::to_string(1 + list.size()) +
            (group.empty() ? "" : " (group " + group + ")") + ": " + names +
            (native ? " (drawn by the game)" : ""));
    }

    // The next page of custom weapons, or the one before; page 1 from page 2. Past the last: nothing.
    void turn(openrac::Mod& mod, const orw::Registry& registry, int by) {
        const std::vector<CustomPage> list = custom_pages(registry);
        // Weapons taken away meanwhile (Developer mode) may have left fewer pages.
        const int to = std::min(page + by, 1 + static_cast<int>(list.size()));
        if (to == page) return;
        if (to < 2) {
            restore(mod, "L2");
        } else {
            fill(mod, registry, list, to);
        }
    }

    // 0.64.0: the weapons in the shown page's cells, for the icon slots; none off page 2.
    void shown_weapons(Screen screen, std::vector<orw::Handle>& out) const {
        if (!on || shown_on != screen) return;
        for (const orw::Handle h : cell)
            if (h != orw::kNoWeapon) out.push_back(h);
    }

    // 0.35.0: the game's Item_Colors for item 33 on the Weapons screen (item_grid_menu_draw,
    // func_003478F0). The game has just put row 33's icon in the icon widget (inv +0x378) and
    // placed it on the cell, and set the XP bar (inv +0x1C8) from row 33; nothing of the cell is
    // drawn yet (docs/20). The widget's place gives the cell; that cell's weapon then gets its own
    // icon (the widget's value), XP bar (max +0x40 and the game's meter_set_value), colours (the
    // game's own Item_Colors again with row 33's version byte set to the weapon's) and, for the
    // checks the game makes after this call, row 33's XP-to-next word (0 at the top level: the
    // game fills the bar) and ammo[33] (the empty-ammo backdrop). `recolour` calls the game's
    // Item_Colors for 33 with the same three out-addresses.
    void native_colors(openrac::Mod& mod, const orw::Registry& registry, orw::rac2::ProxyBackend& backend,
                       const std::function<void()>& recolour) {
        unswap(mod);
        if (!native || !on || shown_on == kNone) return;
        Screen screen = kNone;
        std::uint32_t inv = 0;
        if (find_grid(mod, &screen, &inv) != grid || screen != shown_on) return;
        const bool editor = screen == kEditor;
        // 0.44.0: in the editor the ring (same frame) calls for 33 too, with the grid's widgets
        // left where its last cell was; a ring call has one XP bar hidden, a grid call none.
        if (editor && hidden_bar(mod) != -1) return;
        const auto mem = mod.memory();
        // Weapons (item_grid_menu_draw): panel inv +0x498, icon inv +0x378, meter inv +0x1C8.
        // Editor (DrawItemGrid via radial_menu_draw_info_left): panel *(ed +0x80C), sprite
        // ed +0x7D0, meter ed +0x260 (docs/20).
        const auto& u = orw::rac2::ui();
        namespace ed = orw::rac2::editor;
        const std::uint32_t pos = mem.read<std::uint32_t>(inv + (editor ? ed::kPanel : u.w_panel));
        const std::uint32_t icon_w = inv + (editor ? ed::kSprite : u.w_icon), meter_w = inv + (editor ? ed::kMeter : u.w_meter);
        const std::uint32_t first = mem.read<std::uint32_t>(icon_w), value = mem.read<std::uint32_t>(icon_w + 0x34);
        if (!valid(pos) || !valid(first) || !valid(value)) return;
        // 0.35.1: the first cell's icon sits at panel + (-216, -148) while the grid draws (the
        // draw's own constants, seen by the colours probe); `base_x/y` (0.16.1) is measured after
        // the frame, when the widget has been moved on, so it is not used here. 0.44.0: the
        // editor's at (-209, -130) (probe 3), 53.5 apart across; 47 down as on the Weapons screen.
        const float ox = editor ? 209.0f : 216.0f, oy = editor ? 130.0f : 148.0f;
        const float fx = (mem.read<float>(first) - mem.read<float>(pos) + ox) / 53.5f;
        const float fy = (mem.read<float>(first + 4) - mem.read<float>(pos + 4) + oy) / 47.0f;
        const int col = static_cast<int>(std::lround(fx)), row = static_cast<int>(std::lround(fy));
        if (col < 0 || col >= kColumns || row < 0 || std::fabs(fx - col) > 0.05f || std::fabs(fy - row) > 0.05f) {
            if (!cell_miss_logged) {
                cell_miss_logged = true;
                char b[128];
                std::snprintf(b, sizeof b, "%s page 2: a 33 call off the cells (%.2f, %.2f cells from the first)",
                              editor ? "quick select editor" : "weapons", fx, fy);
                log(b);
            }
            return;
        }
        const int j = row * kColumns + col;
        if (j >= kCells || cell[j] == orw::kNoWeapon) return;
        const orw::Handle h = cell[j];
        if (!native_live) log(std::string(editor ? "quick select editor" : "weapons") + " page 2: the game draws cell " +
                              std::to_string(j) + " as " + registry.def(h)->id);
        if (!native_live) {
            native_live = true;
            saved_6c = backend.proxy_row_u32(0x6C);
            saved_88 = backend.proxy_row_u32(0x88);
            saved_8c = backend.proxy_row_u32(0x8C);
            const std::int32_t saved_ammo = backend.proxy_ammo();
            backend.pause_ammo_sync(true);
            native_undo = [&backend, this, saved_ammo] {
                backend.set_proxy_row_u32(0x6C, saved_6c);
                backend.set_proxy_row_u32(0x88, saved_88);
                backend.set_proxy_row_u32(0x8C, saved_8c);
                backend.set_proxy_ammo(saved_ammo);
                backend.pause_ammo_sync(false);
                log("weapons page 2: row 33 and its ammo put back");
            };
        }
        // Icon (a float in the widget's value pair).
        mem.write<float>(value, static_cast<float>(backend.icon_of(registry, h)));
        // Colours: the game's own, for the weapon's version.
        const std::uint32_t word4 = backend.proxy_row_u32(0x04);
        backend.set_proxy_row_u32(0x04, (word4 & 0xFFFFFF00u) | static_cast<std::uint32_t>(backend.look_version(registry, h) & 0xFF));
        recolour();
        backend.set_proxy_row_u32(0x04, word4);
        // XP bar: progress to the next level; at the top level the game fills it (row +0x6C = 0).
        std::uint32_t into = 0, span = 0;
        registry.level_progress(h, &into, &span);
        backend.set_proxy_row_u32(0x6C, span);
        if (!meter_tried) {
            meter_tried = true;
            meter_set = mod.function<MeterSet>(orw::rac2::ui().fn_meter_set);
            log(meter_set ? "weapons page 2: meter_set_value found" : "weapons page 2: meter_set_value not found");
        }
        if (span > 0 && meter_set) {
            mem.write<std::int32_t>(meter_w + 0x40, static_cast<std::int32_t>(span));
            meter_set(static_cast<std::int32_t>(meter_w), static_cast<std::int32_t>(std::min(into, span)));
        } else if (meter_set) {
            // Top level: full, as the game draws a row with no next level (0.36.1: also for a
            // stand-in cell, whose own row would not make the game fill it).
            mem.write<std::int32_t>(meter_w + 0x40, 100);
            meter_set(static_cast<std::int32_t>(meter_w), 100);
        }
        // The editor has no ammo backdrop and lights no equipped cell (its grid's highlight flag
        // is 0), so that is all there.
        if (editor) return;
        // Ammo, for the empty-ammo backdrop the game checks next.
        const std::int32_t ammo = registry.state(h)->ammo;
        backend.set_proxy_ammo(ammo);
        const std::uint32_t uses = uses_ammo_word(registry, h);
        backend.set_proxy_row_u32(0x88, uses);
        // 0.36.0: the game lights a cell whose id is the item in hand (33): only the active one.
        const orw::Handle active = native_active(backend);
        // 0.52.8: a stock weapon in hand and this custom cell picked (it is equipped when play
        // resumes): the game lights the cell whose id is the item in hand, so this cell is drawn
        // with that id for the moment (put back with the stand-ins), as a stock pick lights at once.
        if (active == orw::kNoWeapon && pick != orw::kNoWeapon && h == pick && valid(grid) && swapped_n < kCells) {
            const int x = backend.hand_item();
            if (x > 0 && x < 56 && x != 33) {
                const std::uint32_t at = grid + static_cast<std::uint32_t>(j * kCellSize) + 6;
                swapped[swapped_n++] = {at, mem.read<std::uint16_t>(at)};
                mem.write<std::uint16_t>(at, static_cast<std::uint16_t>(x));
                if (!pick_lit_logged) {
                    pick_lit_logged = true;
                    log("weapons page 2: the picked cell lit as the item in hand (" + std::to_string(x) + ")");
                }
            }
        }
        if ((active != orw::kNoWeapon || backend.hand_item() == 33) && h != active) {
            const bool red = ammo == 0 && (uses & 0xFFFF) != 0;
            unlight(mod, backend, j, red);
        }
    }
    // Gives cell j the stand-in's id while the game draws it, so that it isn't lit; `red`: with the
    // backdrop of a weapon out of ammo.
    void unlight(openrac::Mod& mod, const orw::rac2::ProxyBackend& backend, int j, bool red) {
        if (!valid(grid) || !set_item_ammo || !set_item_row_u32 || swapped_n >= kCells) return;
        const int x = stand_in(mod, backend, red);
        if (!stand_in_logged) {
            stand_in_logged = true;
            log(x >= 0 ? "weapons page 2: unlit cells drawn with stand-in id " + std::to_string(x)
                       : std::string("weapons page 2: no stand-in id found, every custom cell stays lit"));
        }
        if (x < 0) return;
        const auto mem = mod.memory();
        const std::uint32_t at = grid + static_cast<std::uint32_t>(j * kCellSize) + 6;
        swapped[swapped_n++] = {at, mem.read<std::uint16_t>(at)};
        mem.write<std::uint16_t>(at, static_cast<std::uint16_t>(x));
        stand_in_id = x;
        // Its empty-ammo backdrop: red only if the custom weapon's would be.
        stand_in_ammo = backend.item_ammo(x);
        if ((stand_in_ammo == 0) != red) {
            stand_in_ammo_set = true;
            set_item_ammo(x, red ? 0 : 1);
        }
        // A weapon at its top level has no next level: the game would fill the XP bar over ours.
        stand_in_6c = backend.item_row_u32(x, 0x6C);
        if (static_cast<std::int32_t>(stand_in_6c) <= 0) {
            stand_in_6c_set = true;
            set_item_row_u32(x, 0x6C, 1);
        }
    }
    bool stand_in_logged = false;
    bool pick_lit_logged = false;
    bool cell_miss_logged = false;
    // 0.44.0: the ring's or wheel's slot this Item_Colors call is for: the one XP bar hidden
    // (resident +0x36F28 + 0x48 i, its shown flag a float at the pointer in +0x10; docs/20).
    // -1: none hidden (a grid's call, or the wheel's trailing one), -2: more than one or unknown.
    static int hidden_bar(openrac::Mod& mod) {
        const auto mem = mod.memory();
        const std::uint32_t arena_at = mod.relocate(orw::rac2::ui().arena_ptr);
        if (!valid(arena_at)) return -2;
        const std::uint32_t resident = mem.read<std::uint32_t>(arena_at);
        if (!valid(resident)) return -2;
        int found = -1;
        for (std::uint32_t i = 0; i < 8; ++i) {
            const std::uint32_t flag = mem.read<std::uint32_t>(resident + orw::rac2::ui().xp_bars + 0x48u * i + 0x10u);
            if (!valid(flag)) return -2;
            if (mem.read<float>(flag) == 0.0f) {
                if (found >= 0) return -2;
                found = static_cast<int>(i);
            }
        }
        return found;
    }
    // An item the grid won't light: not 33 nor the one in hand, and one that uses ammo (+0x88, so its
    // empty-ammo test is ammo[x] == 0). Best is one not owned, with no "new" flags (the detail panel
    // reads them for the cursor cell) and an XP row (+0x6C > 0). 0.68.1: a save that owns every weapon
    // has none of those (all custom cells lit), so then an owned one does, the one that needs the least
    // changed for the moment. -1 if none.
    static int stand_in(openrac::Mod& mod, const orw::rac2::ProxyBackend& backend, bool red) {
        const auto mem = mod.memory();
        int best = -1, best_cost = 0;
        for (int x = 1; x < 56; ++x) {
            if (x == 33 || x == backend.hand_item()) continue;
            if ((backend.item_row_u32(x, 0x88) & 0xFFFF) == 0) continue;
            const auto i = static_cast<std::uint32_t>(x);
            const bool owned = mem.read<std::uint8_t>(orw::rac2::g_current_disc->owned + i) != 0;
            const bool is_new = (mem.read<std::uint8_t>(orw::rac2::g_current_disc->is_new + i) & 0x15) != 0;
            const bool top = static_cast<std::int32_t>(backend.item_row_u32(x, 0x6C)) <= 0;
            const bool ammo = (backend.item_ammo(x) == 0) != red;
            const int cost = (is_new ? 8 : 0) + (owned ? 4 : 0) + (owned && ammo ? 2 : 0) + (top ? 1 : 0);
            if (best < 0 || cost < best_cost) {
                best = x;
                best_cost = cost;
            }
        }
        return best;
    }

    void measure(openrac::Mod& mod) {
        const auto mem = mod.memory();
        std::uint32_t inv = 0;
        if (weapons_grid(mod, &inv) == 0) return;
        const std::uint32_t pos = mem.read<std::uint32_t>(inv + orw::rac2::ui().w_panel);
        const std::uint32_t widget = mem.read<std::uint32_t>(inv + orw::rac2::ui().w_icon);
        if (!valid(pos) || !valid(widget)) return;
        int last = -1;
        for (int j = 0; j < kCells; ++j)
            if (mem.read<std::uint8_t>(orw::rac2::g_current_disc->owned + kStock[j]) != 0) last = j;
        if (last < 0) return;
        const float px = mem.read<float>(pos), py = mem.read<float>(pos + 4);
        const float wx = mem.read<float>(widget), wy = mem.read<float>(widget + 4);
        base_x = wx - px - 53.5f * static_cast<float>(last % kColumns);
        base_y = wy - py - 47.0f * static_cast<float>(last / kColumns);
        char b[160];
        std::snprintf(b, sizeof b, "weapons grid measured: panel %.1f %.1f, icon widget %.1f %.1f at cell %d: base %.1f %.1f",
                      px, py, wx, wy, last, base_x, base_y);
        if (!measured) log(b);
        measured = true;
    }

    // An icon key's picture from the game's icon tables, made once into an overlay picture.
    // 0.43.1: a custom weapon's own icon picture by key (icon_store), cached by weapon: slot keys
    // change hands. Set by main.cpp.
    std::function<orw::Handle(std::uint32_t)> icon_handle;
    std::function<const std::vector<std::uint8_t>*(orw::Handle)> icon_picture;
    int image_for(openrac::Mod& mod, std::uint32_t key) {
        if (icon_handle && icon_picture) {
            const orw::Handle h = icon_handle(key);
            const std::vector<std::uint8_t>* px = h ? icon_picture(h) : nullptr;
            if (px) {
                const std::uint32_t own = 0x80000000u | h;
                const auto hit = images.find(own);
                if (hit != images.end()) return hit->second;
                openrac_overlay_image spec{sizeof spec, icon_store::kBig, icon_store::kBig, px->data(), OPENRAC_OVERLAY_IMAGE_SMOOTH};
                int id = mod.api().overlay_image_create(mod.handle(), &spec);
                if (id <= 0) id = -1;
                images[own] = id;
                log("icon of handle " + std::to_string(h) + (id > 0 ? " made into overlay picture " + std::to_string(id) : " not made"));
                return id;
            }
        }
        const auto found = images.find(key);
        if (found != images.end()) return found->second;
        int id = -1;
        const auto mem = mod.memory();
        const std::uint32_t hp = mod.relocate(orw::rac2::ui().hud_tables);
        const std::uint32_t g = icon_store::game_address(hp) ? mem.read<std::uint32_t>(hp) : 0;
        const std::uint32_t elem = icon_store::game_address(hp) ? mem.read<std::uint32_t>(hp + 4) : 0;
        const std::uint32_t pairs = icon_store::game_address(hp) ? mem.read<std::uint32_t>(hp + 8) : 0;
        const std::uint32_t pics = icon_store::game_address(hp) ? mem.read<std::uint32_t>(hp + 12) : 0;
        const std::uint32_t cluts = icon_store::game_address(hp) ? mem.read<std::uint32_t>(hp + 16) : 0;
        std::string why = "tables not found";
        if (icon_store::game_address(g) && icon_store::game_address(elem) && icon_store::game_address(pairs) && icon_store::game_address(pics) && icon_store::game_address(cluts)) {
            const int n = mem.read<std::uint16_t>(g);
            int pair = -1;
            for (int i = 0; i < n && i < 1024; ++i) {
                const std::uint16_t k = mem.read<std::uint16_t>(elem + 8u * static_cast<std::uint32_t>(i));
                if (k == 0xFFFF) break;
                if (k == key) {
                    pair = mem.read<std::int32_t>(elem + 8u * static_cast<std::uint32_t>(i) + 4);
                    break;
                }
            }
            why = "key not in the table";
            if (pair >= 0 && pair < 4096) {
                const std::uint32_t at = pairs + 4u * static_cast<std::uint32_t>(pair);
                const std::uint32_t clut = mem.read<std::uint16_t>(at), pic = mem.read<std::uint16_t>(at + 2);
                const std::uint32_t pixels = mem.read<std::uint32_t>(pics + 8u * pic);
                const std::uint32_t format = mem.read<std::uint32_t>(pics + 8u * pic + 4);
                const std::uint32_t colors = mem.read<std::uint32_t>(cluts + 8u * clut);
                char b[96];
                std::snprintf(b, sizeof b, "pixels %x format %x colours %x", pixels, format, colors);
                why = b;
                // 32 by 32, 8 bits a texel (format 0x05050000, as RACRL's own icon is stored).
                if (icon_store::game_address(pixels) && icon_store::game_address(colors) && (format >> 16) == 0x0505u) {
                    std::vector<std::uint8_t> rgba(32 * 32 * 4);
                    for (int t = 0; t < 1024; ++t) {
                        int index = mem.read<std::uint8_t>(pixels + static_cast<std::uint32_t>(t));
                        // The GS's 256-colour table order: entries 8-15 and 16-23 of each 32 swap.
                        if ((index & 0x18) == 0x08 || (index & 0x18) == 0x10) index ^= 0x18;
                        const std::uint32_t c = colors + 4u * static_cast<std::uint32_t>(index);
                        for (int k = 0; k < 3; ++k) rgba[4 * t + k] = mem.read<std::uint8_t>(c + static_cast<std::uint32_t>(k));
                        const int a = mem.read<std::uint8_t>(c + 3);  // 0x80 is opaque on the GS
                        rgba[4 * t + 3] = static_cast<std::uint8_t>(a >= 0x80 ? 255 : 2 * a);
                    }
                    openrac_overlay_image spec{sizeof spec, 32, 32, rgba.data(), OPENRAC_OVERLAY_IMAGE_SMOOTH};
                    id = mod.api().overlay_image_create(mod.handle(), &spec);
                    if (id <= 0) id = -1;
                }
            }
        }
        log("icon " + std::to_string(key) + (id > 0 ? " made into overlay picture " + std::to_string(id) : " not made: " + why));
        images[key] = id;
        return id;
    }

    // 0.16.4: the game marks the chosen cell by drawing its octagon outline bright; this is that
    // outline as a picture (64 by 52 texels, the cell's shape), drawn over the cell.
    int highlight_image(openrac::Mod& mod) {
        if (highlight != 0) return std::max(0, highlight);
        constexpr int W = 64, H = 52, cut = 9, thick = 4, bottom = 11;
        std::vector<std::uint8_t> rgba(W * H * 4, 0);
        // An octagon from (x0, y0) to (x1, y1) with corners cut `c` texels each way.
        auto octagon = [](int x, int y, int x0, int y0, int x1, int y1, int c) {
            if (x < x0 || x > x1 || y < y0 || y > y1) return false;
            const int dx = std::min(x - x0, x1 - x), dy = std::min(y - y0, y1 - y);
            return dx + dy >= c;
        };
        // 0.16.11: the hole is an octagon too, its bottom raised above the XP slot's band, so its
        // inner corners are angled like the game's (they were square).
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                if (octagon(x, y, 0, 0, W - 1, H - 1, cut) &&
                    !octagon(x, y, thick, thick, W - 1 - thick, H - 1 - bottom, cut - 1)) {
                    std::uint8_t* t = &rgba[4 * (y * W + x)];
                    t[0] = 0x8F; t[1] = 0xD8; t[2] = 0xF5; t[3] = 0xFF;
                }
        openrac_overlay_image spec{sizeof spec, W, H, rgba.data(), OPENRAC_OVERLAY_IMAGE_SMOOTH};
        highlight = mod.api().overlay_image_create(mod.handle(), &spec);
        if (highlight <= 0) highlight = -1;
        log(highlight > 0 ? "cell highlight made" : "cell highlight not made");
        return std::max(0, highlight);
    }

    // Each frame.
    void tick(openrac::Mod& mod, orw::Registry& registry, orw::rac2::ProxyBackend& backend) {
        unswap(mod);
        tick_pages(mod, registry, backend);
        if (orw::rac2::ui_on(orw::rac2::kUiPictures)) tick_picture(mod);  // 0.47.0: per disc
        // 0.36.0 (step 2): the game writes the cursor cell's ammo from ammo[33] and row 33's
        // +0x88/+0x8E, so they are the cursor weapon's before its next update.
        if (native_live && on && shown_on == kWeapons && last_cursor >= 0 && last_cursor < kCells &&
            cell[last_cursor] != orw::kNoWeapon) {
            const orw::Handle c = cell[last_cursor];
            backend.set_proxy_ammo(registry.state(c)->ammo);
            backend.set_proxy_row_u32(0x88, uses_ammo_word(registry, c));
            const int mx = std::max(0, std::min(registry.max_ammo(c), 0xFFFF));
            backend.set_proxy_row_u32(0x8C, (saved_8c & 0x0000FFFFu) | (static_cast<std::uint32_t>(mx) << 16));
        }
        // The overlay's copy.
        Snapshot s;
        // 0.53.1: the page buttons' names for the device in use (Xbox LT/RT, keys, PlayStation),
        // as the port's own prompts and EQS show them.
        if (keyboard_prompts(mod)) {  // 0.53.2: the keys from the settings
            s.prev = prev_keys.label;
            s.next = next_keys.label;
        } else {
            const std::string l = mod.button_label(OPENRAC_PAD_L2), r = mod.button_label(OPENRAC_PAD_R2);
            if (!l.empty()) s.prev = l;
            if (!r.empty()) s.next = r;
        }
        std::uint32_t inv = 0;
        Screen screen = kNone;
        if (find_grid(mod, &screen, &inv) != 0) {
            const auto mem = mod.memory();
            s.weapons = true;
            s.editor = screen == kEditor;
            s.page2 = on;
            s.base_x = base_x;
            s.base_y = base_y;
            const std::uint32_t pos = panel_of(mod, screen, inv);
            if (s.editor && !editor_logged && valid(pos)) {
                editor_logged = true;
                char b[96];
                std::snprintf(b, sizeof b, "quick select editor: panel at %.1f %.1f", mem.read<float>(pos), mem.read<float>(pos + 4));
                log(b);
            }
            if (valid(pos)) {
                s.px = mem.read<float>(pos);
                s.py = mem.read<float>(pos + 4);
            }
            s.page = page;
            s.pages = std::max(page, 1 + static_cast<int>(custom_pages(registry).size()));
            s.group = group;
            if (on) {
                for (int j = 0; j < kCells; ++j) {
                    const orw::Handle h = cell[j];
                    s.image[j] = h ? std::max(0, image_for(mod, backend.icon_of(registry, h))) : 0;
                }
                for (int j = 0; j < kCells; ++j)
                    if (cell[j]) {
                        s.ammo[j] = registry.state(cell[j])->ammo;
                        s.max_ammo[j] = registry.max_ammo(cell[j]);
                        std::uint32_t into = 0, span = 0;
                        registry.level_progress(cell[j], &into, &span);
                        s.xp[j] = span > 0 ? static_cast<float>(into) / static_cast<float>(span) : 0.0f;
                        s.level[j] = registry.state(cell[j])->level;
                        s.top[j] = 1 + static_cast<int>(registry.def(cell[j])->level_xp.size());
                    }
                // 0.16.5: the outline marks the weapon in hand (or the one just picked), as the
                // game marks its equipped weapon; not the cursor.
                const orw::Handle held = pick != orw::kNoWeapon ? pick : backend.in_hand();
                for (int j = 0; j < kCells; ++j)
                    if (held != orw::kNoWeapon && cell[j] == held) s.active = j;
                s.cursor = last_cursor;
                if (last_cursor >= 0 && last_cursor < kCells && cell[last_cursor])
                    s.name = name_levels ? registry.name_with_level(cell[last_cursor]) : registry.name(cell[last_cursor]);
            }
            // Once a run: where the panel and the icon widget are, to place the overlay (5b run 2).
            if (!dumped && valid(pos) && screen == kWeapons) {
                dumped = true;
                std::string w;
                for (std::uint32_t k = 0; k < 16; ++k) {
                    char b[16];
                    std::snprintf(b, sizeof b, " %08x", mem.read<std::uint32_t>(inv + orw::rac2::ui().w_icon + 4 * k));
                    w += b;
                }
                const std::uint32_t first = mem.read<std::uint32_t>(inv + orw::rac2::ui().w_icon);
                char f[160] = "";
                if (valid(first))
                    std::snprintf(f, sizeof f, "; its first field -> %.1f %.1f %.1f %.1f", mem.read<float>(first),
                                  mem.read<float>(first + 4), mem.read<float>(first + 8), mem.read<float>(first + 12));
                char p[64];
                std::snprintf(p, sizeof p, "%.1f %.1f", s.px, s.py);
                log(std::string("weapons screen: panel at ") + p + ", icon widget" + w + f);
            }
        }
        if (!s.weapons && vendor_page) s.vendor = vendor_page(&s.page, &s.pages, &s.group);
        if (s.weapons && on) s.highlight = highlight_image(mod);
        s.native = native && on && shown_on != kNone && screen == shown_on;
        s.native_lit = s.native && screen == kWeapons && native_active(backend) != orw::kNoWeapon;
        // 0.44.0: the editor's grid lights no equipped cell (its highlight flag is 0), so natively
        // drawn it gets no outline either.
        if (s.native && screen == kEditor) s.active = -1;
        std::lock_guard<std::mutex> g(lock);
        snap = s;
    }

    // The page and the buttons to the others, at the top.
    static std::string page_line(const Snapshot& s) {
        return (s.page > 1 ? s.prev + "  < " : "") + "Page " + std::to_string(s.page) + "/" + std::to_string(s.pages) +
               (s.group.empty() ? "" : ": " + s.group) + (s.page < s.pages ? " >  " + s.next : "");
    }
    static void draw_page_line(const openrac_overlay* o, const Snapshot& s) {
        const std::string hint_text = page_line(s);
        const char* hint = hint_text.c_str();
        const float th = 11.0f, tw = o->text_width(o->context, th, hint);
        o->rect(o->context, 256.0f - tw / 2.0f - 6.0f, 18.0f, tw + 12.0f, th + 6.0f, 0x101820C0u);
        o->text(o->context, 256.0f - tw / 2.0f, 21.0f, th, 0xFFFFFFFFu, hint);
    }

    // The overlay (menus): page 2's icons, the page hint and the highlighted weapon's name.
    void draw(const openrac_overlay* o) {
        Snapshot s;
        {
            std::lock_guard<std::mutex> g(lock);
            s = snap;
        }
        if (s.pages < 2 || o == nullptr) return;
        if (s.vendor) draw_page_line(o, s);  // label_claimed is about the pause menu's line
        if (!s.weapons) return;
        if (!label_claimed.load()) draw_page_line(o, s);
        if (!s.page2) return;
        const bool images_ok = openrac::overlay_has_images(o);
        // 0.21.0: the editor's grid is placed from its own panel; its nudge is on top (settings).
        // 0.21.1: measured from the 0.21.0 screenshot, the editor's cells sit 3.6 across and 18.7
        // down from where the Weapons screen's offsets put them.
        if (s.editor) {
            s.px += 3.6f + editor_x;
            s.py += 18.7f + editor_y;
        }
        for (int j = 0; j < kCells; ++j) {
            if (s.image[j] <= 0) continue;
            // The icon's centre (o->image draws centred). Placed from the 0.16.1 screenshot
            // (2560x1440: 5 px a unit across, 3.21 down): 40 units apart across, 50.7 down.
            const float cx = s.px - 148.6f + off_x + 40.0f * static_cast<float>(j % kColumns);
            const float cy = s.py - 127.7f + off_y + 50.7f * static_cast<float>(j / kColumns);
            // 0.16.4: the chosen cell's outline bright, as the game does (no glow, no pulse). The
            // cell is about 57.6 by 46.7 units (image sizes are in units down), centred 1 across
            // and 4 down from the icon (0.16.3 screenshot).
            // 0.49.1: never over a page the game draws: with a stock weapon in hand and a custom one
            // picked (equipped on unpausing) it drew its own, thicker outline off the game's cell.
            if (j == s.active && s.highlight > 0 && images_ok && !s.native)
                o->image(o->context, s.highlight, cx + 1.0f, cy + 4.0f, 57.6f, 46.7f, 0.0f, 0xFFFFFFFFu);
            if (s.native) continue;  // 0.35.0: the game draws the icon and the XP bar
            // 0.16.8: the equipped weapon's icon is lit as well (the game tints its icon teal).
            if (images_ok)
                o->image(o->context, s.image[j], cx, cy, size, size, 0.0f, j == s.active ? 0xB4FFF0FFu : 0xFFFFFFFFu);
            // 0.16.7: the cell's bottom slot is the game's XP bar: black, filled by progress to
            // the next level (black only at the top level, as the game's maxed Lancer shows).
            {
                const float bw = 23.0f, bh = 4.6f, bx = cx - bw / 2.0f, by = cy + 22.4f - bh / 2.0f;
                o->rect(o->context, bx, by, bw, bh, 0x000000FFu);
                // 0.16.9: empty at no XP, filling to the next level; each level past the first fills
                // in its own colour over the last one's full bar; full at the top level.
                static constexpr std::uint32_t kLevelColour[8] = {0x4FC3F7FFu, 0x66E07AFFu, 0xFFD54FFFu, 0xFF9A3CFFu,
                                                                   0xFF5A5AFFu, 0xC07BFFFFu, 0xFF7AD9FFu, 0xFFFFFFFFu};
                const int lv = std::max(1, std::min(8, s.level[j]));
                if (s.top[j] > 1 && s.level[j] >= s.top[j]) {
                    o->rect(o->context, bx, by, bw, bh, kLevelColour[std::max(0, lv - 2)]);  // maxed
                } else {
                    if (lv >= 2) o->rect(o->context, bx, by, bw, bh, kLevelColour[lv - 2]);
                    if (s.xp[j] > 0.0f) o->rect(o->context, bx, by, bw * std::min(1.0f, s.xp[j]), bh, kLevelColour[lv - 1]);
                }
            }
        }
        if (!s.name.empty() && !s.native) {  // 0.36.0: native page 2: the game writes them
            // 0.16.3: the name and ammo where the game writes its own weapon's (measured from the
            // 18 Dec screenshots, from the panel: name centred at +48 +188, ammo at +84 +151).
            const float nh = 14.0f, nw = o->text_width(o->context, nh, s.name.c_str());
            // 0.21.1: in the editor, centred in the empty bar between Equip and Exit (screenshot).
            const float name_x = s.editor ? 0.0f : 48.0f, name_y = s.editor ? 186.0f : 188.0f;
            const float nx = s.px + name_x + text_x - nw / 2.0f, ny = s.py + name_y + text_y - nh / 2.0f;
            o->text(o->context, nx + 1.0f, ny + 1.0f, nh, 0x000000C0u, s.name.c_str());
            o->text(o->context, nx, ny, nh, 0xFFE082FFu, s.name.c_str());
            if (s.cursor >= 0 && s.cursor < kCells && !s.editor) {  // 0.21.1: no ammo in the editor
                char a[48];
                if (s.max_ammo[s.cursor] > 0)
                    std::snprintf(a, sizeof a, "Ammo: %d/%d", s.ammo[s.cursor], s.max_ammo[s.cursor]);
                else
                    std::snprintf(a, sizeof a, "Ammo: -");
                const float ah = 12.0f, aw = o->text_width(o->context, ah, a);
                const float ax = s.px + 84.0f + text_x - aw / 2.0f, ay = s.py + 151.0f + text_y - ah / 2.0f;
                o->text(o->context, ax + 1.0f, ay + 1.0f, ah, 0x000000C0u, a);
                o->text(o->context, ax, ay, ah, 0xFFFFFFFFu, a);
            }
        }
    }

    // 0.53.2: keyboard/mouse page keys (settings page_prev_key/page_next_key). The game's own menu
    // mapping gives no L2/R2 from a keyboard, so these are read here, like EQS's editor keys.
    struct Keys {
        std::vector<int> binds;
        std::string label;
        bool was = false;
        void read(const std::string& names, const char* fallback) {
            binds.clear();
            label = fallback;
            std::size_t at = 0;
            while (at < names.size()) {
                const std::size_t start = names.find_first_not_of(", ", at);
                if (start == std::string::npos) break;
                const std::size_t end = names.find_first_of(", ", start);
                const std::string name = names.substr(start, end == std::string::npos ? std::string::npos : end - start);
                const int b = openrac::bind_from_name(name);
                if (b != OPENRAC_BIND_NONE) {
                    if (binds.empty()) label = key_label(name);
                    binds.push_back(b);
                }
                if (end == std::string::npos) break;
                at = end + 1;
            }
        }
        // True on the tick a key goes down.
        bool pressed(const openrac::Mod& mod) {
            bool down = false;
            if (mod.has_input()) {
                const auto input = mod.input();
                if (input.focused() && !input.overlay())
                    for (int b : binds) down = down || input.held(b) || input.pressed(b);
            }
            const bool edge = down && !was;
            was = down;
            return edge;
        }
        static std::string key_label(const std::string& name) {
            if (name.size() == 4 && name.compare(0, 3, "Key") == 0) return name.substr(3);
            if (name.size() == 6 && name.compare(0, 5, "Digit") == 0) return name.substr(5);
            if (name == "ControlLeft" || name == "ControlRight") return "CTRL";
            if (name == "ShiftLeft" || name == "ShiftRight") return "SHIFT";
            if (name == "AltLeft" || name == "AltRight") return "ALT";
            if (name == "MouseLeft") return "LMB";
            if (name == "MouseRight") return "RMB";
            if (name == "MouseMiddle") return "MMB";
            if (name == "Delete") return "DEL";
            std::string out = name;
            for (char& c : out) if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
            return out;
        }
    };
    Keys prev_keys, next_keys;
    // Whether the player's prompts are keys (as EQS decides: any of these buttons named as a key).
    static bool keyboard_prompts(const openrac::Mod& mod) {
        for (auto button : {OPENRAC_PAD_CROSS, OPENRAC_PAD_TRIANGLE, OPENRAC_PAD_L1, OPENRAC_PAD_R1}) {
            int kind = 0;
            mod.button_label(button, &kind);
            if (kind == OPENRAC_BUTTONS_KEYS) return true;
        }
        return false;
    }

    void tick_pages(openrac::Mod& mod, orw::Registry& registry, orw::rac2::ProxyBackend& backend) {
        std::uint16_t p = pressed;
        pressed = 0;
        if (prev_keys.pressed(mod)) p = static_cast<std::uint16_t>(p | kL2);
        if (next_keys.pressed(mod)) p = static_cast<std::uint16_t>(p | kR2);
        std::uint32_t menu = 0;
        Screen screen = kNone;
        const std::uint32_t g = find_grid(mod, &screen, &menu);
        if (g == 0 || (on && screen != shown_on)) {
            restore(mod, g == 0 ? "screen left" : "screen changed");
            last_cursor = -1;
        }
        if (g == 0) {
            // Play again: the weapon picked on page 2 goes in hand.
            if (pick != orw::kNoWeapon && mod.play_status().phase == OPENRAC_PLAY_PLAYING) {
                const orw::Handle h = pick;
                pick = orw::kNoWeapon;
                log("weapons page 2 pick: " + registry.def(h)->id + " " +
                    orw::to_string(backend.request_hand(registry, h)));
            }
            return;
        }
        const int index = cursor_cell(mod, screen, menu);
        if (!on && (p & kR2) && index >= 0) {
            grid = g;
            if (show(mod, registry, backend, screen)) shown_on = screen;
        } else if (on && (p & (kL2 | kR2)) && index >= 0) {
            turn(mod, registry, p & kL2 ? -1 : 1);
        }
        if (!on || index < 0) return;
        const orw::Handle h = cell[index];
        if (index != last_cursor) {
            last_cursor = index;
            if (h) log("weapons page 2 cursor on " + registry.def(h)->id);
        }
        if (!(p & kCross)) return;
        if (screen == kEditor) {
            // The game's AddMenuItemToRing, for a custom cell: the ring slot gets the weapon (or
            // the refusal sound), and the ring slot moves on either way.
            const auto mem = mod.memory();
            // 0.21.2: as AddMenuItemToRing does, the item goes in the ring entry after ed +0x7CC
            // (the highlighted slot is drawn one on from its index); 0.21.1 put it one before.
            const int ring = mem.read<std::int32_t>(menu + orw::rac2::editor::kRing);
            const int slot = ring >= 7 ? 0 : ring + 1;
            const orw::Result r = h ? backend.assign_quick(registry, slot, h) : orw::Result::Unknown;
            if (beep) beep(r == orw::Result::Ok ? 4 : 5);
            if (h) log("quick select editor page 2: " + registry.def(h)->id + " to slot " + std::to_string(slot) + ": " + orw::to_string(r));
            if (ring >= 0 && ring < 8) mem.write<std::int32_t>(menu + orw::rac2::editor::kRing, slot);
            return;
        }
        if (!h) {
            if (beep) beep(5);  // an empty cell: the game's refusal
            return;
        }
        pick = h;
        if (beep) beep(4);
        log("weapons page 2: " + registry.def(h)->id + " picked (in hand when play resumes)");
    }
};

}  // namespace menu_pages
