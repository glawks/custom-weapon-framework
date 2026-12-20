// 0.38.0 read-only probe (setting picture_probe): where the pause menus' weapon picture comes from
// (docs/22). The game streams it from disc into a MenuStream buffer (UpdateMenuPreviewTexture,
// func_002D9DA0): an 8-bit picture {+8 width, +0xC height, +0x20 palette of 256 RGBA, +0x420
// pixels}, uploaded with register_8bit_texture into g_map_overlay_state's (0x1C4FA0) CLUT and
// image blocks (+0x24C, +0x250; TEX0 at +0x268). The Weapons screen's stream is thought to be
// D_00259C78 (picture index = its +0x58 "fixed" = g_selected_item_material 0x1ADB10 = the row's
// +0x06). This logs, on change, each candidate stream's fields and the material, and writes each
// picture it sees once to data_dir()/picture-probe/<material>.ppm (palette applied) with its
// size. Reads game memory only. Remove with its setting and the call in main.cpp.
#pragma once

#include <openrac/mod.hpp>

#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace picture_probe {

struct Probe {
    std::function<void(const std::string&)> log;
    std::array<std::string, 3> last{};
    std::string last_overlay;
    std::set<std::uint32_t> dumped;

    static bool valid(std::uint32_t a) { return a >= 0x100000 && a < 0x1FFFF00; }

    void tick(openrac::Mod& mod) {
        const auto mem = mod.memory();
        const std::uint32_t mode = mod.relocate(0x001A8BB0u);
        if (!valid(mode) || mem.read<std::int32_t>(mode) != 3) return;  // pause menus only
        const std::uint32_t mat_at = mod.relocate(0x001ADB10u);
        const std::int32_t material = valid(mat_at) ? mem.read<std::int32_t>(mat_at) : -99;
        static const std::uint32_t kStreams[3] = {0x00259C78u, 0x00259E70u, 0x0025E2B8u};
        for (int i = 0; i < 3; ++i) {
            const std::uint32_t s = mod.relocate(kStreams[i]);
            if (!valid(s)) continue;
            const std::uint32_t flags = mem.read<std::uint32_t>(s + 0x34);
            const std::int32_t state = mem.read<std::int32_t>(s + 0x44);
            const std::uint32_t buf = mem.read<std::uint32_t>(s + 0x48);
            const std::int32_t loaded = mem.read<std::int32_t>(s + 0x50);
            const std::int32_t fixed = mem.read<std::int32_t>(s + 0x58);
            const std::uint32_t entries = mem.read<std::uint32_t>(s + 0x30);
            char b[200];
            std::snprintf(b, sizeof b, "stream %08x: flags %x state %d buffer %08x loaded %d fixed %d entries %08x (material %d)",
                          kStreams[i], flags, state, buf, loaded, fixed, entries, material);
            if (last[i] != b) {
                last[i] = b;
                log(std::string("picture probe: ") + b);
            }
            if (state == 2 && valid(buf) && loaded >= 0 && dumped.insert((kStreams[i] << 8) ^ static_cast<std::uint32_t>(loaded)).second)
                dump(mod, buf, kStreams[i], loaded);
        }
        const std::uint32_t ov = mod.relocate(0x001C4FA0u);
        if (valid(ov)) {
            char b[160];
            std::snprintf(b, sizeof b, "overlay: page %d clut %x image %x tex0 %016llx", mem.read<std::int32_t>(ov + 0x230),
                          mem.read<std::uint32_t>(ov + 0x24C), mem.read<std::uint32_t>(ov + 0x250),
                          static_cast<unsigned long long>(mem.read<std::uint64_t>(ov + 0x268)));
            if (last_overlay != b) {
                last_overlay = b;
                log(std::string("picture probe: ") + b);
            }
        }
    }

    void dump(openrac::Mod& mod, std::uint32_t buf, std::uint32_t stream, std::int32_t index) {
        const auto mem = mod.memory();
        const std::int32_t w = mem.read<std::int32_t>(buf + 8), h = mem.read<std::int32_t>(buf + 0xC);
        char b[200];
        std::snprintf(b, sizeof b, "picture of stream %08x index %d: %d x %d, header %08x %08x %08x %08x", stream, index, w, h,
                      mem.read<std::uint32_t>(buf), mem.read<std::uint32_t>(buf + 4), mem.read<std::uint32_t>(buf + 0x10),
                      mem.read<std::uint32_t>(buf + 0x14));
        log(std::string("picture probe: ") + b);
        if (w <= 0 || h <= 0 || w > 1024 || h > 1024) return;
        std::array<std::uint32_t, 256> pal{};
        for (int i = 0; i < 256; ++i) {
            // PS2 CSM1 palettes swap index bits 3 and 4.
            const int j = (i & 0xE7) | ((i & 0x08) << 1) | ((i & 0x10) >> 1);
            pal[static_cast<std::size_t>(i)] = mem.read<std::uint32_t>(buf + 0x20 + 4 * static_cast<std::uint32_t>(j));
        }
        std::vector<std::uint8_t> rgb(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
        for (std::int32_t y = 0; y < h; ++y)
            for (std::int32_t x = 0; x < w; ++x) {
                const std::uint8_t k = mem.read<std::uint8_t>(buf + 0x420 + static_cast<std::uint32_t>(y * w + x));
                const std::uint32_t c = pal[k];
                const std::size_t o = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3;
                rgb[o] = static_cast<std::uint8_t>(c & 0xFF);
                rgb[o + 1] = static_cast<std::uint8_t>((c >> 8) & 0xFF);
                rgb[o + 2] = static_cast<std::uint8_t>((c >> 16) & 0xFF);
            }
        const std::string dir = mod.data_dir();
        if (dir.empty()) return;
        std::error_code ec;
        const auto folder = std::filesystem::u8path(dir) / "picture-probe";
        std::filesystem::create_directories(folder, ec);
        char name[64];
        std::snprintf(name, sizeof name, "%08x-%d.ppm", stream, index);
        std::ofstream out(folder / name, std::ios::binary | std::ios::trunc);
        out << "P6\n" << w << " " << h << "\n255\n";
        out.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
        log(std::string("picture probe: wrote ") + (folder / name).string());
    }
};

}  // namespace picture_probe
