// 0.46.0 (docs/24 step A2): a read-only check of the menu, wheel, vendor, picture and icon
// addresses on a disc where those features are still off (PAL, NTSC-U v2.00), or on any disc with
// the setting disc_check on (NTSC-U v1.01 as the known-good comparison).
// SPDX-License-Identifier: GPL-3.0-or-later
//
// It never writes game memory. Each check logs once when it first passes, and once (with what it
// read) when it first fails; a later pass is logged too. Every value comes from discs.hpp
// Disc::Ui, the same table the features use, so a pass here is what turning a group on needs.
#pragma once
#include <openrac/mod.hpp>

#include "backend/rac2/discs.hpp"
#include "icon_store.hpp"  // game_address

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <set>
#include <string>

namespace disc_check {

namespace r2 = orw::rac2;

// The Weapons screen's stock grid (menu_pages.hpp kStock; NTSC-U v1.01 probe).
constexpr std::uint16_t kStock[24] = {30, 42, 22, 24, 23, 41, 26, 45, 31, 29, 37, 27,
                                      28, 25, 32, 16, 18, 12, 53, 14, 17, 43, 44, 9};

struct Check {
    std::function<void(const std::string&)> log;
    std::map<std::string, int> state;  // 1 passed, -1 failed (logged)
    std::set<std::uint32_t> pages_seen;
    bool functions_done = false;
    int frames = 0;

    static bool valid(std::uint32_t a) { return a >= 0x100000 && a < 0x1FFFF00; }
    static bool sane(float f, float lo, float hi) { return std::isfinite(f) && f >= lo && f <= hi; }

    void result(const std::string& name, bool ok, const std::string& detail) {
        int& s = state[name];
        const int want = ok ? 1 : -1;
        if (s == want || (s == 1 && !ok)) return;  // once a pass, a later miss is not news
        s = want;
        log(std::string("disc check ") + name + ": " + (ok ? "PASS" : "FAIL") + (detail.empty() ? "" : " (" + detail + ")"));
    }
    static std::string hex(std::uint32_t v) {
        char b[16];
        std::snprintf(b, sizeof b, "%x", v);
        return b;
    }

    void tick(openrac::Mod& mod) {
        const auto& u = r2::ui();
        const auto mem = mod.memory();
        if (!functions_done) {
            functions_done = true;
            log(std::string("disc check: on for ") + r2::g_current_disc->version +
                " (read only; open the Weapons screen, page through it, the Quick Select editor, the wheel, a vendor)");
            const char* names[] = {u.fn_menu_sound, u.fn_meter_set, u.fn_hud_alloc, u.fn_euler_basis, u.fn_text_by_id};
            const char* what[] = {"menu sound", "meter_set_value", "hud_alloc_mem", "euler_rotation_basis", "GetLocalizedString"};
            for (int i = 0; i < 5; ++i)
                result(std::string("function ") + what[i], mod.function<void (*)()>(names[i]) != nullptr, names[i]);
        }
        if (mod.loaded_level() < 0) return;
        ++frames;
        const std::uint32_t mode_at = mod.relocate(u.game_mode), arena_at = mod.relocate(u.arena_ptr);
        const std::int32_t mode = valid(mode_at) ? mem.read<std::int32_t>(mode_at) : -1;
        const std::uint32_t arena = valid(arena_at) ? mem.read<std::uint32_t>(arena_at) : 0;
        result("arena pointer", valid(arena), "at " + hex(arena_at) + " = " + hex(arena));
        if (mode == 3) result("game mode 3 (pause) seen", true, "");
        if (mode == 5) result("game mode 5 (vendor) seen", true, "");
        // Visited flags: the level being played is marked visited.
        {
            const int lv = mod.loaded_level();
            if (lv > 0 && lv < 64 && frames > 120) {
                const int v = mem.read<std::uint8_t>(u.visited + static_cast<std::uint32_t>(lv));
                int bad = 0;
                for (int i = 0; i < 32; ++i) bad += mem.read<std::uint8_t>(u.visited + static_cast<std::uint32_t>(i)) > 1;
                result("visited flags", v != 0 && bad == 0, "level " + std::to_string(lv) + " = " + std::to_string(v) + ", " + std::to_string(bad) + " bytes over 1");
            }
        }
        // The item last held.
        {
            const std::int32_t h = mem.read<std::int32_t>(u.last_held);
            result("last held item", h >= -1 && h < 56, std::to_string(h));
        }
        // HUD icon tables and pool.
        {
            const std::uint32_t hp = mod.relocate(u.hud_tables);
            const std::uint32_t g = valid(hp) ? mem.read<std::uint32_t>(hp) : 0, elem = valid(hp) ? mem.read<std::uint32_t>(hp + 4) : 0;
            const bool elem_ok = icon_store::game_address(elem);  // ours may be in the mods' memory (0.64.0)
            const int n = valid(g) ? mem.read<std::uint16_t>(g) : -1;
            const int first = elem_ok ? mem.read<std::uint16_t>(elem) : -1;
            result("icon tables", valid(g) && elem_ok && n >= 20 && n <= 400 && (first & 0xFF00) == 0xEA00,
                   "header " + hex(g) + " count " + std::to_string(n) + ", first key " + hex(static_cast<std::uint32_t>(first)));
            const std::uint32_t pa = mod.relocate(u.hud_pool), pe = mod.relocate(u.hud_pool + 4);
            const std::uint32_t cur = valid(pa) ? mem.read<std::uint32_t>(pa) : 0, end = valid(pe) ? mem.read<std::uint32_t>(pe) : 0;
            result("HUD pool", valid(cur) && valid(end) && cur <= end && end - cur < 0x100000,
                   "cursor " + hex(cur) + " end " + hex(end) + " free " + std::to_string(end >= cur ? end - cur : 0));
        }
        // The quick select wheel: its cache's items are the quick select slots' items.
        {
            const std::uint32_t ca = mod.relocate(u.wheel_count), ia = mod.relocate(u.wheel_page), pa = mod.relocate(u.wheel_pages);
            const std::int32_t count = valid(ca) ? mem.read<std::int32_t>(ca) : -1, index = valid(ia) ? mem.read<std::int32_t>(ia) : -1;
            const std::uint32_t list = valid(pa) ? mem.read<std::uint32_t>(pa) : 0;
            const std::uint32_t cache = valid(list) ? mem.read<std::uint32_t>(list) : 0;
            if (count == 8 && index == 0 && valid(cache)) {
                int same = 0, filled = 0;
                std::string items;
                for (std::uint32_t s = 0; s < 8; ++s) {
                    const std::int32_t c = mem.read<std::int32_t>(cache + 0x1C * s + 0x18);
                    const std::int32_t q = mem.read<std::int32_t>(r2::g_current_disc->quick_select + 4 * s);
                    same += c == q;
                    filled += q != 0;
                    items += (s ? "," : "") + std::to_string(c) + "/" + std::to_string(q);
                }
                if (filled > 0) result("wheel cache = quick select", same == 8, "cache/slots " + items);
            } else if (frames > 600) {
                result("wheel cache = quick select", false, "count " + std::to_string(count) + " page " + std::to_string(index) + " cache " + hex(cache));
            }
            const std::uint32_t el = mod.relocate(u.hud_elements) + 3 * 0x90;
            const int fade = valid(el) ? mem.read<std::uint8_t>(el + 0x70) : -1;
            const std::int32_t hover = valid(el) ? mem.read<std::int32_t>(el + 0x74) : -99;
            if (fade > 0 && fade <= 8) result("wheel open seen (HUD element 3)", hover >= -1 && hover < 8, "hover " + std::to_string(hover));
            const std::uint32_t wc = mod.relocate(u.wheel_close), ws = mod.relocate(u.wheel_selection);
            if (valid(ws)) {
                const std::int32_t sel = mem.read<std::int32_t>(ws);
                if (sel >= 0 && sel < 8) result("wheel closed selection", true, std::to_string(sel) + ", close frame " + std::to_string(valid(wc) ? mem.read<std::int32_t>(wc) : -1));
            }
        }
        // Pause menus.
        const std::uint32_t pause = mod.relocate(u.pause_state);
        if (mode == 3 && valid(pause) && mem.read<std::int32_t>(pause + 4) > 0 && valid(arena)) {
            const std::uint32_t page = mem.read<std::uint32_t>(pause + 20);
            if (pages_seen.insert(page).second && pages_seen.size() <= 12)
                log("disc check: pause page " + hex(page) + " (Weapons " + hex(mod.relocate(u.weapons_page)) + ", editor " +
                    hex(mod.relocate(u.editor_page)) + ")");
            if (page == mod.relocate(u.weapons_page)) weapons_screen(mod, arena);
            if (page == mod.relocate(u.editor_page)) editor_screen(mod, arena);
        }
        // Vendor.
        if (mode == 5) {
            const std::uint32_t v = mod.relocate(u.vendor_state);
            const std::int32_t n = valid(v) ? mem.read<std::int32_t>(v + 0x740) : -1, c = valid(v) ? mem.read<std::int32_t>(v + 0x80) : -1;
            if (n > 0) {
                int bad = 0;
                std::string first;
                for (int i = 0; i < n && i < 64; ++i) {
                    const std::uint32_t e = v + 0x140u + 0x18u * static_cast<std::uint32_t>(i);
                    const std::int32_t item = mem.read<std::int32_t>(e), kind = mem.read<std::int32_t>(e + 4);
                    bad += !(item > 0 && item < 56 && (kind == 0 || kind == 1));
                    if (i < 4) first += (i ? "," : "") + std::to_string(item) + ":" + std::to_string(kind);
                }
                result("vendor list", n <= 64 && c >= 0 && c < n && bad == 0,
                       std::to_string(n) + " entries, cursor " + std::to_string(c) + ", first " + first + ", " + std::to_string(bad) + " odd");
            }
            const std::uint32_t pose = mod.relocate_level(0, u.pose_table);
            if (valid(pose)) {
                // 0.46.1: the size is the place's w (+0x1C); 0.46.0 read the turn's w (+0x0C), 0 by design.
                const float s30 = mem.read<float>(pose + 64 * 30 + 28), s42 = mem.read<float>(pose + 64 * 42 + 28);
                result("preview pose table", sane(s30, 0.01f, 100.0f) && sane(s42, 0.01f, 100.0f),
                       "Lancer size " + std::to_string(s30) + ", Gravity Bomb " + std::to_string(s42));
            } else {
                result("preview pose table", false, "not relocated: " + hex(pose));
            }
        }
    }

    void weapons_screen(openrac::Mod& mod, std::uint32_t arena) {
        const auto& u = r2::ui();
        const auto mem = mod.memory();
        const std::uint32_t grid = mod.relocate(u.weapons_grid), inv = arena + u.weapons_obj;
        int match = 0;
        std::string ids;
        for (int j = 0; j < 24; ++j) {
            const int id = valid(grid) ? mem.read<std::uint16_t>(grid + 10u * static_cast<std::uint32_t>(j) + 6) : -1;
            match += id == kStock[j];
            if (j < 6) ids += (j ? "," : "") + std::to_string(id);
        }
        result("Weapons grid", match == 24, std::to_string(match) + "/24 stock ids, first " + ids);
        const std::uint32_t panel = mem.read<std::uint32_t>(inv + u.w_panel);
        const float px = valid(panel) ? mem.read<float>(panel) : NAN, py = valid(panel) ? mem.read<float>(panel + 4) : NAN;
        result("Weapons panel", sane(px, 0, 512) && sane(py, 0, 448), std::to_string(px) + ", " + std::to_string(py));
        const std::int32_t cx = mem.read<std::int32_t>(inv + u.w_cursor), cy = mem.read<std::int32_t>(inv + u.w_cursor + 4);
        result("Weapons cursor", cx >= 0 && cx < 4 && cy >= 0 && cy < 6, std::to_string(cx) + ", " + std::to_string(cy));
        const std::uint32_t icon_place = mem.read<std::uint32_t>(inv + u.w_icon), icon_value = mem.read<std::uint32_t>(inv + u.w_icon + 0x34);
        if (valid(icon_place) && valid(icon_value) && valid(panel)) {
            const float dx = mem.read<float>(icon_place) - px, dy = mem.read<float>(icon_place + 4) - py;
            const float key = mem.read<float>(icon_value);
            result("Weapons icon widget", sane(dx, -300, 300) && sane(dy, -300, 300) && key >= 59904.0f && key < 61440.0f,
                   "at panel + " + std::to_string(dx) + ", " + std::to_string(dy) + ", icon " + std::to_string(key));
        } else {
            result("Weapons icon widget", false, "place " + hex(icon_place) + " value " + hex(icon_value));
        }
        const std::uint32_t meter = inv + u.w_meter;
        const std::int32_t mmax = mem.read<std::int32_t>(meter + 0x40);
        result("Weapons XP meter", mmax >= 0 && mmax < 1000000, "max " + std::to_string(mmax));
        // The picture stream.
        const std::uint32_t s = mod.relocate(u.picture_stream);
        const std::int32_t st = valid(s) ? mem.read<std::int32_t>(s + 0x44) : -1;
        if (st == 2 || st == 4) {
            const std::uint32_t buf = mem.read<std::uint32_t>(s + 0x48 + (st == 2 ? 0 : 4));
            const std::int32_t w = valid(buf) ? mem.read<std::int32_t>(buf + 8) : -1, h = valid(buf) ? mem.read<std::int32_t>(buf + 0xC) : -1;
            result("Weapons picture stream", w == 256 && h == 256, "state " + std::to_string(st) + ", picture " + std::to_string(w) + "x" + std::to_string(h));
        } else if (st < 0 || st > 8) {
            result("Weapons picture stream", false, "state " + std::to_string(st));
        }
    }

    void editor_screen(openrac::Mod& mod, std::uint32_t arena) {
        namespace ed = r2::editor;
        const auto& u = r2::ui();
        const auto mem = mod.memory();
        const std::uint32_t e = arena + u.editor_obj;
        const std::uint32_t panel = mem.read<std::uint32_t>(e + ed::kPanel);
        const float px = valid(panel) ? mem.read<float>(panel) : NAN, py = valid(panel) ? mem.read<float>(panel + 4) : NAN;
        result("editor panel", sane(px, 0, 512) && sane(py, 0, 448), std::to_string(px) + ", " + std::to_string(py));
        const std::int32_t side = mem.read<std::int32_t>(e + ed::kGridSide), ring = mem.read<std::int32_t>(e + ed::kRing);
        const std::int32_t cx = mem.read<std::int32_t>(e + ed::kCursor), cy = mem.read<std::int32_t>(e + ed::kCursor + 4);
        const std::int32_t sel = mem.read<std::int32_t>(e + ed::kSelected);
        result("editor fields", (side == 0 || side == 1) && ring >= -1 && ring < 8 && cx >= 0 && cx < 4 && cy >= 0 && cy < 6 && sel >= 0 && sel < 56,
               "side " + std::to_string(side) + " ring " + std::to_string(ring) + " cursor " + std::to_string(cx) + "," +
                   std::to_string(cy) + " item " + std::to_string(sel));
        int ok = 0;
        for (std::uint32_t i = 0; i < 8; ++i) ok += valid(mem.read<std::uint32_t>(arena + u.xp_bars + 0x48u * i + 0x10u));
        result("ring XP bars", ok == 8, std::to_string(ok) + "/8 bars");
    }
};

}  // namespace disc_check
