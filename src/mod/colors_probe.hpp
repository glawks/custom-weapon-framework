// 0.32.0: read-only probe of the Item_Colors hook (shop_choose_item_colors, func_00336F20 on
// NTSC-U v1.01) in the four menus that call it (docs/20):
//   Weapons grid    item_grid_menu_draw  func_003478F0  (menu = resident + 0x39590)
//   editor grid     DrawItemGrid         func_00337210  (menu = resident + 0x3A388, via 0x00340498)
//   editor ring     func_0033FB98                        (same menu, slots 0..7)
//   in-game wheel   UpdateItemStatusHud  func_0034CEA0  (slots 0..7, then the selected item)
// It only reads. The hook calls the game's own function first and returns its colours as they
// are. Each call is noted (item, the caller's colour local's address, which tells call sites
// apart, the grid widgets' places and the ring/wheel bars' shown flags); the calls of one burst
// (one frame: no gap of 4 ms) are logged as one line, and only when that line differs from the
// last one logged for the same menu. Setting colors_probe; remove this file and its two uses in
// main.cpp to take it out.
#pragma once

#include <openrac/mod.hpp>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace colors_probe {

struct Call {
    int item = 0;
    std::uint32_t colour_at = 0;  // the caller's local (a stack address: one per call site)
    float icon_dx = NAN, icon_dy = NAN;    // grid icon widget's place minus the panel's
    float icon = NAN;                      // the icon the widget holds
    float meter_dx = NAN, meter_dy = NAN;  // grid meter widget's place minus the panel's
    int meter_max = 0;
    int bars_hidden = 0;  // ring/wheel bars (resident + 0x36F28 + i*0x48) whose shown flag is 0
};

struct Probe {
    std::function<void(const std::string&)> log;
    std::string context;
    std::vector<Call> calls;
    std::chrono::steady_clock::time_point last{};
    std::map<std::string, std::string> logged;  // context -> last line
    int bursts = 0;

    static bool valid(std::uint32_t a) { return a >= 0x100000 && a < 0x1FFFF00; }

    static bool place(openrac::Mod& mod, std::uint32_t widget, float* x, float* y) {
        const auto mem = mod.memory();
        const std::uint32_t first = mem.read<std::uint32_t>(widget);
        if (!valid(first)) return false;
        *x = mem.read<float>(first);
        *y = mem.read<float>(first + 4);
        return true;
    }

    // The menu as the hook sees it: vendor, Weapons, editor (with its +0x81C state) or play.
    static std::string where(openrac::Mod& mod, std::uint32_t* menu, std::uint32_t* panel, std::uint32_t* resident,
                             int* screen) {
        const auto mem = mod.memory();
        *menu = *panel = *resident = 0;
        *screen = 0;
        const std::uint32_t mode = mod.relocate(0x001A8BB0u), pause = mod.relocate(0x001F2840u);
        const std::uint32_t arena_at = mod.relocate(0x001A8CFCu);
        if (!valid(mode) || !valid(pause) || !valid(arena_at)) return "unknown";
        *resident = mem.read<std::uint32_t>(arena_at);
        const std::int32_t m = mem.read<std::int32_t>(mode);
        if (m == 5) return "vendor";
        if (m != 3 || mem.read<std::int32_t>(pause + 4) <= 0) return "mode " + std::to_string(m);
        const std::uint32_t page = mem.read<std::uint32_t>(pause + 20);
        if (!valid(*resident)) return "pause (no resident)";
        if (page == mod.relocate(0x00259D40u)) {
            *screen = 1;
            *menu = *resident + 0x39590u;
            *panel = mem.read<std::uint32_t>(*menu + 0x498);
            return "weapons";
        }
        if (page == mod.relocate(0x0025A058u)) {
            *screen = 2;
            *menu = *resident + 0x3A388u;
            *panel = mem.read<std::uint32_t>(*menu + 0x80C);
            return "editor (+0x81C " + std::to_string(mem.read<std::int32_t>(*menu + 0x81C)) + ")";
        }
        char b[32];
        std::snprintf(b, sizeof b, "pause page %08x", page);
        return b;
    }

    // After the game's own Item_Colors: note the call.
    void seen(openrac::Mod& mod, std::int32_t item, std::uint32_t colour_at) {
        const auto now = std::chrono::steady_clock::now();
        if (!calls.empty() && now - last > std::chrono::milliseconds(4)) flush();
        last = now;
        std::uint32_t menu, panel, resident;
        int screen;
        const std::string ctx = where(mod, &menu, &panel, &resident, &screen);
        if (!calls.empty() && ctx != context) flush();
        context = ctx;
        if (calls.size() >= 64) return;
        const auto mem = mod.memory();
        Call c;
        c.item = item;
        c.colour_at = colour_at;
        float px = 0, py = 0;
        const bool have_panel = valid(panel) && (px = mem.read<float>(panel), py = mem.read<float>(panel + 4), true);
        if (screen != 0 && valid(menu) && have_panel) {
            // Weapons: icon +0x378, meter +0x1C8. Editor grid: icon (sprite) +0x7D0, meter +0x260.
            const std::uint32_t icon_w = menu + (screen == 1 ? 0x378u : 0x7D0u);
            const std::uint32_t meter_w = menu + (screen == 1 ? 0x1C8u : 0x260u);
            float x, y;
            if (place(mod, icon_w, &x, &y)) c.icon_dx = x - px, c.icon_dy = y - py;
            const std::uint32_t value = mem.read<std::uint32_t>(icon_w + 0x34);
            if (valid(value)) c.icon = mem.read<float>(value);
            if (place(mod, meter_w, &x, &y)) c.meter_dx = x - px, c.meter_dy = y - py;
            c.meter_max = mem.read<std::int32_t>(meter_w + 0x40);
        }
        if (valid(resident)) {
            for (std::uint32_t i = 0; i < 8; ++i) {
                const std::uint32_t flag = mem.read<std::uint32_t>(resident + 0x36F28u + 0x48u * i + 0x10u);
                if (valid(flag) && mem.read<float>(flag) == 0.0f) c.bars_hidden |= 1 << i;
            }
        }
        calls.push_back(c);
    }

    void flush() {
        if (calls.empty()) return;
        ++bursts;
        std::string line = "colors probe [" + context + "] " + std::to_string(calls.size()) + " calls:";
        char b[192];
        for (const Call& c : calls) {
            std::snprintf(b, sizeof b, " id %d @%06x", c.item, c.colour_at);
            line += b;
            if (!std::isnan(c.icon_dx)) {
                std::snprintf(b, sizeof b, " icon(%.1f,%.1f)=%.0f meter(%.1f,%.1f) max %d", c.icon_dx, c.icon_dy, c.icon,
                              c.meter_dx, c.meter_dy, c.meter_max);
                line += b;
            }
            std::snprintf(b, sizeof b, " bars0 %02x;", c.bars_hidden);
            line += b;
        }
        calls.clear();
        auto& prev = logged[context];
        if (line != prev) {
            prev = line;
            log(line + " (burst " + std::to_string(bursts) + ")");
        }
    }
};

}  // namespace colors_probe
