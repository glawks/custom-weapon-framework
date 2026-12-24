// 0.41.0 (docs/23): custom weapon icons, owned by the framework.
//
// Mods submit pixels (set_icon_pixels, or the descriptor's icon_picture); the framework keeps
// each weapon's 32 by 32, 256-colour icon in its own memory and, once per level load (in play,
// after the game's own HUD pool allocations), puts every icon that fits into the game's icon
// tables in ONE batch: one hud_alloc_mem block holding all the pictures and one new copy of the
// four tables (icons, frames, textures, palettes) with all of them added at the end of bank 1,
// as RACRL's icons.h does for one. No mod writes the tables any more.
//
// NTSC-U v1.01 addresses (level-program globals, relocated): table pointers 0x1B1888
// {+0 header (u16 icon count, scanned up to; 0.41.1 raises it), +4 icons, +8 frames, +12 textures, +16 palettes}; HUD pool cursor 0x1B1880, end
// 0x1B1884; hud_alloc_mem func_0028B2B8.
//
// 0.64.0 (docs/28): on an OpenRAC with guest_block (interface 1.43), the slots' pictures and our copy
// of the tables live in a block of game memory that level loads leave alone, below the program
// (0xA0000 to 0xFF000), so the HUD pool is not touched and every level has all the slots. Older
// OpenRACs keep using the HUD pool.
#pragma once

#include <openrac/mod.hpp>
#include "backend/rac2/discs.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "core/registry.hpp"
#include "weapon_picture.hpp"  // csm1

namespace icon_store {

constexpr int kSide = 32;                    // the game's icon: 32 by 32, 8 bits a texel
constexpr std::uint32_t kPictureBytes = 2048;  // 1024 palette (256 RGBA, CSM1 order) + 1024 texels
constexpr std::uint32_t kFirstKey = 61520;   // key = kFirstKey + handle (stock keys and RACRL's 61515 are below)
constexpr std::uint32_t kSpare = 512;        // left free in the HUD pool after a batch

// Game memory a HUD table or picture may be in: the mods' blocks (guest_block, from 0xA0000) and the
// program's own memory above them.
inline bool game_address(std::uint32_t a) { return a >= 0xA0000 && a < 0x1FFFF00; }

constexpr int kBig = 256;  // 0.42.0: the sharp picture's size (stand-in mode); 128 before 0.67.0

struct Icon {
    std::array<std::uint8_t, kPictureBytes> planes{};  // as the game reads it
    std::vector<std::uint8_t> big;                     // kBig x kBig RGBA, fitted the same way
};

// RGBA (w by h) to the game's icon: fitted, kept in shape, into 32 by 32 (the rest see-through),
// each texel the average of an 8 by 8 grid of samples (colour weighted by opacity), then at most
// 256 colours (exact when the picture has that few; else median cut).
inline bool make(const std::uint8_t* rgba, int w, int h, Icon* out, std::string* why) {
    if (rgba == nullptr || w <= 0 || h <= 0 || w > 4096 || h > 4096) {
        *why = "no pixels, or a size out of 1..4096";
        return false;
    }
    // Fitted, kept in shape, into side x side; each texel the average of a grid of samples.
    auto fit = [&](int side, int grid) {
        const float scale = static_cast<float>(side) / static_cast<float>(std::max(w, h));
        const float bw = w * scale, bh = h * scale;
        const float bx = (side - bw) * 0.5f, by = (side - bh) * 0.5f;
        std::vector<std::array<float, 4>> out(static_cast<std::size_t>(side) * side);
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                float a = 0, r = 0, g = 0, b = 0;
                for (int j = 0; j < grid; ++j)
                    for (int i = 0; i < grid; ++i) {
                        const float u = x + (i + 0.5f) / grid, v = y + (j + 0.5f) / grid;
                        if (u < bx || u >= bx + bw || v < by || v >= by + bh) continue;
                        const int sx = std::clamp(static_cast<int>((u - bx) / scale), 0, w - 1);
                        const int sy = std::clamp(static_cast<int>((v - by) / scale), 0, h - 1);
                        const std::uint8_t* p = rgba + (static_cast<std::size_t>(sy) * w + sx) * 4;
                        const float pa = p[3];
                        a += pa;
                        r += p[0] * pa;
                        g += p[1] * pa;
                        b += p[2] * pa;
                    }
                out[static_cast<std::size_t>(y) * side + x] =
                    a > 0 ? std::array<float, 4>{r / a, g / a, b / a, a / (grid * grid)} : std::array<float, 4>{0, 0, 0, 0};
            }
        return out;
    };
    const std::vector<std::array<float, 4>> px = fit(kSide, 8);
    {
        const std::vector<std::array<float, 4>> hi = fit(kBig, 4);
        // Where it is see-through, the picture's average colour (no dark fringe when scaled).
        float sum[3] = {0, 0, 0}, wsum = 0;
        for (const auto& c : hi) {
            for (int k = 0; k < 3; ++k) sum[k] += c[static_cast<std::size_t>(k)] * c[3];
            wsum += c[3];
        }
        out->big.assign(static_cast<std::size_t>(kBig) * kBig * 4, 0);
        for (std::size_t i = 0; i < hi.size(); ++i)
            for (int k = 0; k < 4; ++k) {
                float v = hi[i][static_cast<std::size_t>(k)];
                if (k < 3 && hi[i][3] < 1.0f) v = wsum > 0 ? sum[k] / wsum : 0.0f;
                out->big[i * 4 + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(std::clamp(std::lround(v), 0L, 255L));
            }
    }
    // Each texel as the game's RGBA (alpha 0..0x80).
    auto word = [](const std::array<float, 4>& c) {
        const auto q = [](float v) { return static_cast<std::uint32_t>(std::clamp(std::lround(v), 0L, 255L)); };
        const std::uint32_t a = static_cast<std::uint32_t>(std::clamp(std::lround(c[3] * 128.0f / 255.0f), 0L, 128L));
        return a == 0 ? 0u : (q(c[0]) | q(c[1]) << 8 | q(c[2]) << 16 | a << 24);
    };
    std::vector<std::uint32_t> words(px.size());
    for (std::size_t i = 0; i < px.size(); ++i) words[i] = word(px[i]);
    std::vector<std::uint32_t> palette = words;
    std::sort(palette.begin(), palette.end());
    palette.erase(std::unique(palette.begin(), palette.end()), palette.end());
    std::vector<std::uint8_t> index(px.size());
    if (palette.size() <= 256) {
        for (std::size_t i = 0; i < px.size(); ++i)
            index[i] = static_cast<std::uint8_t>(std::lower_bound(palette.begin(), palette.end(), words[i]) - palette.begin());
    } else {
        // Median cut on (r, g, b, a), 256 boxes.
        std::vector<std::uint32_t> idx(px.size());
        for (std::size_t i = 0; i < idx.size(); ++i) idx[i] = static_cast<std::uint32_t>(i);
        struct Box { std::size_t from, to; };
        std::vector<Box> boxes{{0, idx.size()}};
        while (boxes.size() < 256) {
            int pick = -1, channel = 0;
            float widest = 0;
            for (std::size_t k = 0; k < boxes.size(); ++k) {
                if (boxes[k].to - boxes[k].from < 2) continue;
                for (int c = 0; c < 4; ++c) {
                    float mn = 1e9f, mx = -1e9f;
                    for (std::size_t i = boxes[k].from; i < boxes[k].to; ++i) {
                        const float v = px[idx[i]][static_cast<std::size_t>(c)];
                        mn = std::min(mn, v);
                        mx = std::max(mx, v);
                    }
                    if (mx - mn > widest) {
                        widest = mx - mn;
                        pick = static_cast<int>(k);
                        channel = c;
                    }
                }
            }
            if (pick < 0) break;
            Box& box = boxes[static_cast<std::size_t>(pick)];
            const std::size_t mid = (box.from + box.to) / 2;
            std::nth_element(idx.begin() + static_cast<std::ptrdiff_t>(box.from), idx.begin() + static_cast<std::ptrdiff_t>(mid),
                             idx.begin() + static_cast<std::ptrdiff_t>(box.to), [&](std::uint32_t l, std::uint32_t r) {
                                 return px[l][static_cast<std::size_t>(channel)] < px[r][static_cast<std::size_t>(channel)];
                             });
            const Box second{mid, box.to};
            box.to = mid;
            boxes.push_back(second);
        }
        palette.assign(boxes.size(), 0);
        for (std::size_t k = 0; k < boxes.size(); ++k) {
            std::array<float, 4> s{0, 0, 0, 0};
            for (std::size_t i = boxes[k].from; i < boxes[k].to; ++i)
                for (int c = 0; c < 4; ++c) s[static_cast<std::size_t>(c)] += px[idx[i]][static_cast<std::size_t>(c)];
            const float n = static_cast<float>(std::max<std::size_t>(1, boxes[k].to - boxes[k].from));
            for (auto& v : s) v /= n;
            palette[k] = word(s);
            for (std::size_t i = boxes[k].from; i < boxes[k].to; ++i) index[idx[i]] = static_cast<std::uint8_t>(k);
        }
    }
    out->planes.fill(0);
    for (std::size_t k = 0; k < palette.size(); ++k) {
        const std::size_t at = static_cast<std::size_t>(weapon_picture::csm1(static_cast<int>(k))) * 4;
        for (int c = 0; c < 4; ++c) out->planes[at + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(palette[k] >> (8 * c));
    }
    std::copy(index.begin(), index.end(), out->planes.begin() + 1024);
    why->clear();
    return true;
}

struct Store {
    std::function<void(const std::string&)> log;
    // Called for each weapon installed this level, with its key.
    std::function<void(orw::Handle, std::uint32_t)> installed;

    static std::uint32_t key_of(orw::Handle h) { return kFirstKey + h; }

    void set(orw::Handle h, const Icon& icon) {
        if (icons.size() <= h) {
            icons.resize(h + 1);
            have.resize(h + 1, false);
        }
        icons[h] = icon;
        have[h] = true;
        if (h < sharp_rgb.size()) sharp_rgb[h].clear();
    }
    bool has(orw::Handle h) const { return h < have.size() && have[h]; }

    // 0.42.0 (milestone 4 probe, setting icon_standin): 0 = each icon its own 32 by 32 picture;
    // 16, 32 or 64 = stand-ins of that size sharing one palette, drawn by the port from a kBig by
    // kBig picture (sharp_cells). The port takes only the colours from that picture: the icon's
    // shape (its opacity) is the stand-in's own, so its size sets how sharp the outline is. Set
    // before the first level load.
    int standin = 0;
    // 0.43.0: the most stand-in slots a level gets (setting icon_slots; fewer when memory is short).
    int max_slots = 32;
    static constexpr std::uint32_t kSlotKey = 61600;  // slot s has key kSlotKey + s

    // 0.43.1: the weapon whose icon a key shows now (0 none), and its kBig by kBig RGBA picture,
    // for the framework's own overlay pages (the editor's page 2), which cannot read a stand-in.
    orw::Handle handle_of_key(std::uint32_t key) const {
        if (key >= kSlotKey && key - kSlotKey < slot_owner.size()) return slot_owner[key - kSlotKey];
        if (key >= kFirstKey && key - kFirstKey < icons.size() && have[key - kFirstKey]) return key - kFirstKey;
        return orw::kNoWeapon;
    }
    const std::vector<std::uint8_t>* picture_of(orw::Handle h) const {
        return has(h) && !icons[h].big.empty() ? &icons[h].big : nullptr;
    }

    // Milestone 6: gives the slots to the first weapons of `order` that have icons (most wanted
    // first), keeping a weapon in its slot while it stays wanted. A weapon that loses its slot
    // shows its look's icon (installed(h, 0)).
    void assign(openrac::Mod& mod, const std::vector<orw::Handle>& order) {
        const std::size_t n = slot_owner.size();
        std::vector<orw::Handle> want;
        for (orw::Handle h : order)
            if (want.size() < n && has(h) && std::find(want.begin(), want.end(), h) == want.end()) want.push_back(h);
        const std::vector<orw::Handle> before = slot_owner;
        for (orw::Handle& h : slot_owner)
            if (h != orw::kNoWeapon && std::find(want.begin(), want.end(), h) == want.end()) h = orw::kNoWeapon;
        for (orw::Handle h : want) {
            if (std::find(slot_owner.begin(), slot_owner.end(), h) != slot_owner.end()) continue;
            const auto free_slot = std::find(slot_owner.begin(), slot_owner.end(), orw::kNoWeapon);
            if (free_slot == slot_owner.end()) break;
            *free_slot = h;
        }
        if (slot_owner == before) return;
        // The port matches a texture to its sharp picture as the texels change, so those go first.
        if (count() > kSharpAll && resend_sharp) resend_sharp();
        auto say = [&](std::size_t s2, orw::Handle h, const std::string& what) {
            if (!log || slot_logs >= 200) return;
            log("icon slot " + std::to_string(s2) + ": handle " + std::to_string(h) + what);
            ++slot_logs;
        };
        for (std::size_t s2 = 0; s2 < n; ++s2) {
            if (slot_owner[s2] == before[s2]) continue;
            if (before[s2] != orw::kNoWeapon) {
                if (installed) installed(before[s2], 0);
                say(s2, before[s2], " leaves it (its look's icon)");
            }
            paint(mod, s2);
        }
        for (std::size_t s2 = 0; s2 < n; ++s2) {
            if (slot_owner[s2] == before[s2] || slot_owner[s2] == orw::kNoWeapon) continue;
            if (installed) installed(slot_owner[s2], kSlotKey + static_cast<std::uint32_t>(s2));
            say(s2, slot_owner[s2], " (key " + std::to_string(kSlotKey + s2) + ")");
        }
    }

    // 0.65.0: the port takes 64 sharp pages from a mod, weapon pictures included. Up to this many
    // icons are all given once; with more, those in the slots, given again as the slots change.
    static constexpr std::size_t kSharpAll = 40;
    std::function<void()> resend_sharp;  // gives the port the pages again (menu_pages' send_sharp)

    // The stand-ins' sharper pictures, one page per icon (S by S, scale kBig / S), for sharp_cells.
    // The data stays owned by the store.
    struct SharpPage { openrac_sharp_cell cell; int size, scale; };
    void sharp_pages(std::vector<SharpPage>& out) {
        if (standin == 0) return;
        const int S = standin, scale = kBig / S;
        const bool all = count() <= kSharpAll;
        for (orw::Handle h = 0; h < icons.size(); ++h) {
            if (!have[h]) continue;
            if (!all && std::find(slot_owner.begin(), slot_owner.end(), h) == slot_owner.end()) continue;
            if (sharp_rgb.size() <= h) {
                sharp_rgb.resize(h + 1);
                sharp_big.resize(h + 1);
            }
            if (sharp_rgb[h].empty()) {
                const std::vector<std::uint8_t> tex = standin_texels(h);
                sharp_rgb[h].resize(static_cast<std::size_t>(S) * S * 3);
                for (int i = 0; i < S * S; ++i) {
                    const int col = tex[static_cast<std::size_t>(i)] & 15;
                    const std::uint32_t c = colour(col);
                    for (int k = 0; k < 3; ++k) sharp_rgb[h][static_cast<std::size_t>(i) * 3 + k] = static_cast<std::uint8_t>(c >> (8 * k));
                }
                sharp_big[h].resize(static_cast<std::size_t>(kBig) * kBig * 3);
                for (int i = 0; i < kBig * kBig; ++i)
                    for (int k = 0; k < 3; ++k)
                        sharp_big[h][static_cast<std::size_t>(i) * 3 + k] = icons[h].big[static_cast<std::size_t>(i) * 4 + k];
            }
            SharpPage pg{};
            pg.cell.size = sizeof pg.cell;
            pg.cell.x = 0;
            pg.cell.y = 0;
            pg.cell.w = S;
            pg.cell.h = S;
            pg.cell.rgb = sharp_rgb[h].data();
            pg.cell.sharp = sharp_big[h].data();
            pg.size = S;
            pg.scale = scale;
            out.push_back(pg);
        }
    }
    std::size_t count() const { return static_cast<std::size_t>(std::count(have.begin(), have.end(), true)); }

    // Once per level load, in play: one batch for every icon that fits, in `order` (most wanted
    // first; handles without an icon are skipped).
    void tick(openrac::Mod& mod, std::uint32_t loads, bool playing, int level, const std::vector<orw::Handle>& order) {
        if (level < 0 || count() == 0) return;
        if (tick_block(mod, loads, playing, level, order)) return;
        // 0.43.0 (milestone 6): the slots follow what is wanted now, in menus too (the game uploads
        // these textures again every frame, so new texels show at the next frame).
        if (loads == done) {
            if (slot_loads == loads && !slot_owner.empty()) assign(mod, order);
            return;
        }
        if (!playing) return;
        done = loads;
        loads_now = loads;
        slot_owner.clear();
        install(mod, level, order, 0);
    }

private:
    // ---- 0.64.0: the block of game memory (guest_block), one for the whole run ----
    // {header, shared palette, kBlockSlots textures of standin by standin, our copy of the four tables}.
    static constexpr std::uint32_t kBlockSlots = 32;
    static constexpr std::uint32_t kBlockPalette = 256;
    static constexpr std::uint32_t kBlockTablesMax = 12288;  // the game's are about 4 KB, ours add 24 bytes a slot
    std::uint32_t block_texture() const { return static_cast<std::uint32_t>(standin * standin); }
    std::uint32_t block_tables() const { return kBlockPalette + 1024 + block_texture() * kBlockSlots; }
    std::uint32_t block_bytes() const { return block_tables() + kBlockTablesMax; }
    // What the block holds, so a savestate that brings back other contents is seen: which run
    // painted it, how many slots its tables have, and each slot's weapon.
    struct BlockHeader {
        std::uint32_t run, slots;
        std::array<std::uint32_t, kBlockSlots> owner;
    };
    static_assert(sizeof(BlockHeader) <= kBlockPalette);

    std::uint32_t block = 0;         // where it is now; 0 while the slots are in the HUD pool
    std::uint32_t tried_loads = ~0u, tried_elem = 0;  // the tables an install was last tried on
    const std::uint32_t run = static_cast<std::uint32_t>(std::chrono::system_clock::now().time_since_epoch().count()) | 1u;

    BlockHeader header_now() const {
        BlockHeader b{};
        b.run = run;
        b.slots = static_cast<std::uint32_t>(slot_owner.size());
        std::copy(slot_owner.begin(), slot_owner.end(), b.owner.begin());
        return b;
    }

    // Slot `s`'s texels (empty without a weapon), and the block's header with them.
    void paint(openrac::Mod& mod, std::size_t s) {
        void* to = mod.memory().pointer(slot_tex[s]);
        std::memset(to, 0, slot_bytes);
        if (slot_owner[s] != orw::kNoWeapon) {
            const std::vector<std::uint8_t> tex = standin_texels(slot_owner[s]);
            std::memcpy(to, tex.data(), std::min<std::size_t>(tex.size(), slot_bytes));
        }
        if (block != 0) mod.memory().write(block, header_now());
    }

    // The block at `at` holds `slots` slots its tables point to: paints them all, each weapon in the
    // slot it had, and tells the keys again.
    void use_block(openrac::Mod& mod, std::uint32_t at, std::uint32_t slots) {
        for (std::size_t s = slots; s < slot_owner.size(); ++s)
            if (slot_owner[s] != orw::kNoWeapon && installed) installed(slot_owner[s], 0);
        slot_owner.resize(slots, orw::kNoWeapon);
        block = at;
        slot_bytes = block_texture();
        slot_loads = loads_now;
        slot_tex.resize(slots);
        const std::vector<std::uint8_t> pal = shared_palette();
        std::memcpy(mod.memory().pointer(at + kBlockPalette), pal.data(), pal.size());
        for (std::uint32_t s = 0; s < slots; ++s) {
            slot_tex[s] = at + kBlockPalette + 1024 + block_texture() * s;
            paint(mod, s);
            if (slot_owner[s] != orw::kNoWeapon && installed) installed(slot_owner[s], kSlotKey + s);
        }
    }

    // One tick with the block; false when there is none to use (the HUD pool is used then).
    bool tick_block(openrac::Mod& mod, std::uint32_t loads, bool playing, int level, const std::vector<orw::Handle>& order) {
        if (standin < 16) return false;
        // Asked for each time: a savestate from another run may move it.
        std::uint32_t at = mod.guest_block("hud-icons", block_bytes());
        if (at == 0 && standin > 16) {
            // No mod memory, or not enough left: the smallest stand-ins, which the HUD pool has room for.
            if (log) log("icons: no room for " + std::to_string(standin) + " by " + std::to_string(standin) + " stand-ins: 16 by 16");
            standin = 16;
            sharp_rgb.clear();
            sharp_big.clear();
            if (resend_sharp) resend_sharp();
            at = mod.guest_block("hud-icons", block_bytes());
        }
        if (at == 0) return false;
        const auto mem = mod.memory();
        const std::uint32_t hp = mod.relocate(orw::rac2::ui().hud_tables);
        const std::uint32_t elem = valid(hp) ? mem.read<std::uint32_t>(hp + 4) : 0;
        if (elem == at + block_tables()) {
            // Our tables are the game's. Painted again after a level load that kept them, and when a
            // savestate brought back other slots than we remember.
            const BlockHeader now = mem.read<BlockHeader>(at), ours = header_now();
            const bool same = at == block && std::memcmp(&now, &ours, sizeof now) == 0;
            if (!same || slot_loads != loads) {
                if (!playing || now.slots < 1 || now.slots > kBlockSlots) return true;
                loads_now = loads;
                use_block(mod, at, now.slots);
                if (log) log("icons: the slots in the mod memory block painted again");
            }
            assign(mod, order);
            return true;
        }
        // The game's own tables (a level load made them again, or a savestate from before ours).
        if (!playing) return true;
        if (tried_loads == loads && tried_elem == elem) {
            // Tried on these already: they went to the HUD pool, or could not be used.
            if (block == 0 && slot_loads == loads && !slot_owner.empty()) assign(mod, order);
            return true;
        }
        tried_loads = loads;
        done = loads;
        loads_now = loads;
        install(mod, level, order, at);
        // What the game has now: ours in the HUD pool when the block's tables were too small.
        tried_elem = mem.read<std::uint32_t>(hp + 4);
        return true;
    }

    std::vector<orw::Handle> slot_owner;  // by slot (stand-in mode), this level
    std::vector<std::uint32_t> slot_tex;  // each slot's texels
    std::uint32_t slot_bytes = 0, slot_loads = ~0u, loads_now = 0;
    int slot_logs = 0;
    std::vector<std::vector<std::uint8_t>> sharp_rgb, sharp_big;  // by handle (stand-in mode)

    // The shared palette: index (alpha level << 4) | colour, 16 levels of see-through (0..0x80) by
    // 16 colours that only tell the stand-ins apart (the port draws the real picture).
    static std::uint32_t colour(int c) {
        return static_cast<std::uint32_t>((c & 3) * 85) | static_cast<std::uint32_t>(((c >> 2) & 3) * 85) << 8 | 170u << 16;
    }
    static std::vector<std::uint8_t> shared_palette() {
        std::vector<std::uint8_t> pal(1024, 0);
        for (int i = 0; i < 256; ++i) {
            const std::uint32_t rgb = colour(i & 15);
            const std::uint32_t a = static_cast<std::uint32_t>(((i >> 4) * 128 + 7) / 15);
            const std::size_t at = static_cast<std::size_t>(weapon_picture::csm1(i)) * 4;
            for (int k = 0; k < 3; ++k) pal[at + static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(rgb >> (8 * k));
            pal[at + 3] = static_cast<std::uint8_t>(a);
        }
        return pal;
    }
    // A stand-in's texels: its colour pattern (from the handle, so no two match) and its picture's
    // opacity averaged down to S by S, in 16 levels.
    std::vector<std::uint8_t> standin_texels(orw::Handle h) const {
        const int S = standin, cell = kBig / S;
        std::vector<std::uint8_t> out(static_cast<std::size_t>(std::max(16, S * S)), 0);
        const Icon& ic = icons[h];
        for (int y = 0; y < S; ++y)
            for (int x = 0; x < S; ++x) {
                std::uint32_t sum = 0;
                for (int j = 0; j < cell; ++j)
                    for (int i = 0; i < cell; ++i)
                        sum += ic.big[(static_cast<std::size_t>(y * cell + j) * kBig + static_cast<std::size_t>(x * cell + i)) * 4 + 3];
                const int level = static_cast<int>((sum * 15u + 255u * cell * cell / 2) / (255u * cell * cell));
                std::uint32_t z = (h * 2654435761u) ^ (static_cast<std::uint32_t>(x) * 40503u) ^ (static_cast<std::uint32_t>(y) * 9973u * 31u);
                z ^= z >> 13;
                z *= 0x5bd1e995u;
                z ^= z >> 15;
                out[static_cast<std::size_t>(y) * S + x] = static_cast<std::uint8_t>((std::min(level, 15) << 4) | (z & 15u));
            }
        return out;
    }

    std::vector<Icon> icons;  // by handle
    std::vector<bool> have;
    std::uint32_t done = ~0u;
    using Alloc = std::uint32_t (*)(int, int, int, int);
    Alloc alloc = nullptr;
    bool alloc_tried = false;

    static bool valid(std::uint32_t a) { return game_address(a); }

    // `lasting`: the block of mod memory to put the slots and tables in; 0 takes the HUD pool.
    void install(openrac::Mod& mod, int level, const std::vector<orw::Handle>& order, std::uint32_t lasting) {
        const auto mem = mod.memory();
        char b[320];
        const std::uint32_t hp = mod.relocate(orw::rac2::ui().hud_tables);
        const std::uint32_t pool_at = mod.relocate(orw::rac2::ui().hud_pool), pool_end_at = mod.relocate(orw::rac2::ui().hud_pool + 4);
        if (!alloc_tried) {
            alloc_tried = true;
            alloc = mod.function<Alloc>(orw::rac2::ui().fn_hud_alloc);
            if (log) log(alloc ? "icons: hud_alloc_mem found" : "icons: hud_alloc_mem not found on this disc");
        }
        auto fail = [&](const std::string& why) {
            if (log) log("icons for level " + std::to_string(level) + ": none installed: " + why);
        };
        if (!valid(hp) || !valid(pool_at)) return fail("tables not found");
        const std::uint32_t g = mem.read<std::uint32_t>(hp), elem = mem.read<std::uint32_t>(hp + 4),
                            frames = mem.read<std::uint32_t>(hp + 8), textures = mem.read<std::uint32_t>(hp + 12),
                            palettes = mem.read<std::uint32_t>(hp + 16);
        if (!valid(g) || !valid(elem) || !valid(frames) || !valid(textures) || !valid(palettes))
            return fail("tables not found");
        const int n = mem.read<std::uint16_t>(g), p = mem.read<std::uint16_t>(g + 2);
        const int c = mem.read<std::int32_t>(g + 36), t = mem.read<std::int32_t>(g + 68);
        if (n < 1 || n > 256 || p < 1 || p > 1024 || c < 1 || c > 256 || t < 1 || t > 512)
            return fail("table counts out of range");
        // The terminator, and any of our keys already there (the tables were not rebuilt).
        int last = -1;
        std::vector<orw::Handle> present;
        for (int i = 0; i < n; ++i) {
            const std::uint32_t id = mem.read<std::uint16_t>(elem + 8u * i);
            if (id == 0xFFFF) {
                last = i;
                break;
            }
            if (id >= kSlotKey && id < kSlotKey + 64) return fail("slots already in the tables (kept)");
            if (id >= kFirstKey && id - kFirstKey < icons.size() && have[id - kFirstKey]) present.push_back(id - kFirstKey);
        }
        if (!present.empty()) {
            for (orw::Handle h : present)
                if (installed) installed(h, key_of(h));
            return fail(std::to_string(present.size()) + " already in the tables (kept)");
        }
        if (last < 0 || frames - elem != 8u * n || palettes - frames != 4u * p || textures - palettes != 8u * c)
            return fail("tables not laid out as expected");
        const int cp = mem.read<std::int32_t>(g + 24), tp = mem.read<std::int32_t>(g + 56);
        if (cp <= 0 || cp > c || tp <= 0 || tp > t) return fail("bank 1 totals out of range");
        for (int i = 2; i <= 4; ++i)
            if (mem.read<std::int32_t>(g + 20 + i * 4) < cp || mem.read<std::int32_t>(g + 52 + i * 4) < tp)
                return fail("later bank totals below bank 1's");
        std::vector<orw::Handle> want;
        for (orw::Handle h : order)
            if (has(h) && std::find(want.begin(), want.end(), h) == want.end()) want.push_back(h);
        // 0.42.0: stand-in mode (S = standin, 16/32/64): one palette shared by every icon and an S by S
        // texture each; the port draws the full picture over it (sharp_cells). Else each icon has
        // its own 256-colour palette and 32 by 32 texture.
        const std::uint32_t S = static_cast<std::uint32_t>(standin);
        const std::uint32_t tex_bytes = S ? std::max(16u, S * S) : 1024u;
        const std::uint32_t log2s = S == 8 ? 3u : S == 16 ? 4u : S == 64 ? 6u : 5u;
        const auto pals = [&](std::uint32_t k) { return S ? (k ? 1u : 0u) : k; };
        const auto pictures_bytes = [&](std::uint32_t k) { return 1024u * pals(k) + tex_bytes * k; };
        const auto tables_bytes = [&](std::uint32_t k) { return 8u * (n + k) + 4u * (p + k) + 8u * (t + k) + 8u * (c + pals(k)); };
        const std::uint32_t pool = mem.read<std::uint32_t>(pool_at), pool_end = mem.read<std::uint32_t>(pool_end_at);
        const std::int64_t free_before = static_cast<std::int64_t>(pool_end) - static_cast<std::int64_t>(pool);
        // 0.43.0 (milestone 5): in stand-in mode the textures are fixed slots, at most max_slots,
        // that weapons take turns in (assign); otherwise one picture per weapon.
        std::uint32_t k = static_cast<std::uint32_t>(want.size());
        if (S) k = std::min<std::uint32_t>(k, static_cast<std::uint32_t>(std::max(1, max_slots)));
        if (lasting != 0) {
            // Always the same number of slots, whatever is installed: the memory is ours anyway.
            const std::uint32_t all = std::clamp<std::uint32_t>(static_cast<std::uint32_t>(std::max(1, max_slots)), 1u, kBlockSlots);
            if (tables_bytes(all) <= kBlockTablesMax) {
                k = all;
            } else {
                if (log) log("icons: the tables need " + std::to_string(tables_bytes(all)) + " bytes, more than the mod memory block has: the HUD pool is used");
                lasting = 0;
            }
        }
        if (lasting == 0) {
            if (block != 0) slot_owner.clear();
            block = 0;
        }
        while (lasting == 0 && k > 0 && static_cast<std::int64_t>(pictures_bytes(k) + tables_bytes(k) + kSpare) > free_before) --k;
        if (k == 0) {
            std::snprintf(b, sizeof b, "the HUD pool has %lld bytes free; one icon needs %u (tables %u + pictures %u) + %u spare",
                          static_cast<long long>(free_before), pictures_bytes(1) + tables_bytes(1), tables_bytes(1), pictures_bytes(1), kSpare);
            return fail(b);
        }
        const std::uint32_t kp = pals(k);
        const std::uint32_t bytes = pictures_bytes(k) + tables_bytes(k);
        if (lasting == 0 && !alloc) return fail("no hud_alloc_mem");
        const std::uint32_t pictures = lasting ? lasting + kBlockPalette : alloc(static_cast<int>(bytes), 0, 0, 0);
        if (!valid(pictures) || !valid(pictures + bytes)) return fail("hud_alloc_mem gave no block");
        const std::uint32_t texels = pictures + 1024u * kp;  // stand-in mode: after the shared palette
        const std::uint32_t e = lasting ? lasting + block_tables() : pictures + pictures_bytes(k), q = e + 8u * (n + k), a = q + 4u * (p + k), b0 = a + 8u * (t + k);
        // Pictures: [palette][textures] in stand-in mode, [palette, texels] per icon otherwise.
        auto palette_at = [&](std::uint32_t j) { return S ? pictures : pictures + kPictureBytes * j; };
        auto texture_at = [&](std::uint32_t j) { return S ? texels + tex_bytes * j : pictures + kPictureBytes * j + 1024u; };
        if (S) {
            const std::vector<std::uint8_t> pal = shared_palette();
            std::memcpy(mem.pointer(pictures), pal.data(), 1024);
            for (std::uint32_t j = 0; j < k; ++j) std::memset(mem.pointer(texture_at(j)), 0, tex_bytes);  // empty: see-through
        } else {
            for (std::uint32_t j = 0; j < k; ++j)
                std::memcpy(mem.pointer(pictures + kPictureBytes * j), icons[want[j]].planes.data(), kPictureBytes);
        }
        // Icons: the stock ones, ours before the terminator, then the terminator (and any after it).
        for (int i = 0; i < n; ++i) {
            const std::uint32_t to = static_cast<std::uint32_t>(i < last ? i : i + static_cast<int>(k));
            mem.write<std::uint32_t>(e + 8u * to, mem.read<std::uint32_t>(elem + 8u * i));
            mem.write<std::uint32_t>(e + 8u * to + 4, mem.read<std::uint32_t>(elem + 8u * i + 4));
        }
        // Frames: later banks' palettes move up by kp, textures by k.
        for (int i = 0; i < p; ++i) {
            int clut = mem.read<std::uint16_t>(frames + 4u * i), img = mem.read<std::uint16_t>(frames + 4u * i + 2);
            if (clut >= cp && clut < c) clut += static_cast<int>(kp);
            if (img >= tp && img < t) img += static_cast<int>(k);
            mem.write<std::uint16_t>(q + 4u * i, static_cast<std::uint16_t>(clut));
            mem.write<std::uint16_t>(q + 4u * i + 2, static_cast<std::uint16_t>(img));
        }
        for (int i = 0; i < t; ++i) {
            const std::uint32_t to = static_cast<std::uint32_t>(i < tp ? i : i + static_cast<int>(k));
            mem.write<std::uint32_t>(a + 8u * to, mem.read<std::uint32_t>(textures + 8u * i));
            mem.write<std::uint32_t>(a + 8u * to + 4, mem.read<std::uint32_t>(textures + 8u * i + 4));
        }
        for (int i = 0; i < c; ++i) {
            const std::uint32_t to = static_cast<std::uint32_t>(i < cp ? i : i + static_cast<int>(kp));
            mem.write<std::uint32_t>(b0 + 8u * to, mem.read<std::uint32_t>(palettes + 8u * i));
            mem.write<std::uint32_t>(b0 + 8u * to + 4, mem.read<std::uint32_t>(palettes + 8u * i + 4));
        }
        for (std::uint32_t j = 0; j < kp; ++j) {
            mem.write<std::uint32_t>(b0 + 8u * (cp + j), palette_at(j));
            mem.write<std::uint32_t>(b0 + 8u * (cp + j) + 4, 0);
        }
        for (std::uint32_t j = 0; j < k; ++j) {
            mem.write<std::uint32_t>(e + 8u * (last + j), (S ? kSlotKey + j : key_of(want[j])) | (1u << 16));  // id, 1 frame
            mem.write<std::uint32_t>(e + 8u * (last + j) + 4, static_cast<std::uint32_t>(p) + j);  // its first frame
            mem.write<std::uint16_t>(q + 4u * (p + j), static_cast<std::uint16_t>(cp + static_cast<int>(S ? 0 : j)));
            mem.write<std::uint16_t>(q + 4u * (p + j) + 2, static_cast<std::uint16_t>(tp + static_cast<int>(j)));
            mem.write<std::uint32_t>(a + 8u * (tp + j), texture_at(j));
            mem.write<std::uint32_t>(a + 8u * (tp + j) + 4, (log2s << 16) | (log2s << 24));  // VRAM place 0, log2 w, log2 h
        }
        // 0.41.1: the icon count too (the framework's own overlay lookup stops there).
        mem.write<std::uint16_t>(g, static_cast<std::uint16_t>(n + static_cast<int>(k)));
        // Bank totals (SetupGifPaging and LinkHudBank use them), then the tables themselves.
        for (int i = 1; i <= 4; ++i) {
            mem.write<std::int32_t>(g + 20 + i * 4, mem.read<std::int32_t>(g + 20 + i * 4) + static_cast<std::int32_t>(kp));
            mem.write<std::int32_t>(g + 52 + i * 4, mem.read<std::int32_t>(g + 52 + i * 4) + static_cast<std::int32_t>(k));
        }
        mem.write<std::uint32_t>(hp + 4, e);
        mem.write<std::uint32_t>(hp + 8, q);
        mem.write<std::uint32_t>(hp + 12, a);
        mem.write<std::uint32_t>(hp + 16, b0);
        const std::int64_t free_after = static_cast<std::int64_t>(mem.read<std::uint32_t>(pool_end_at)) -
                                        static_cast<std::int64_t>(mem.read<std::uint32_t>(pool_at));
        std::snprintf(b, sizeof b,
                      "icons for level %d (%s): %u %s for %zu weapons in %s, %u bytes at %x (pictures %u, tables %u: "
                      "%d icons, %d frames, %d palettes, %d textures); HUD pool free %lld -> %lld",
                      level, S == 0 ? "full 32x32" : S == 16 ? "stand-ins 16x16" : S == 32 ? "stand-ins 32x32" : "stand-ins 64x64",
                      k, S ? "slots" : "pictures", want.size(), lasting ? "mod memory" : "the HUD pool", bytes, pictures, pictures_bytes(k), tables_bytes(k), n, p, c, t,
                      static_cast<long long>(free_before), static_cast<long long>(free_after));
        if (log) log(b);
        if (lasting != 0) {
            use_block(mod, lasting, k);
            assign(mod, order);
            return;
        }
        if (S) {
            slot_owner.assign(k, orw::kNoWeapon);
            slot_tex.resize(k);
            for (std::uint32_t j = 0; j < k; ++j) slot_tex[j] = texture_at(j);
            slot_bytes = tex_bytes;
            slot_loads = loads_now;
            assign(mod, order);
            return;
        }
        for (std::uint32_t j = 0; j < k; ++j)
            if (installed) installed(want[j], key_of(want[j]));
        if (k < want.size() && log) {
            std::string rest;
            for (std::size_t j = k; j < want.size(); ++j) rest += (rest.empty() ? "" : ", ") + std::to_string(want[j]);
            log("icons for level " + std::to_string(level) + ": no room for handles " + rest + " (their look's icon)");
        }
    }
};

}  // namespace icon_store
