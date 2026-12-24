// The icon slots (docs/23, docs/28) against a made-up game: 32 MB of memory with a HUD pool and icon
// tables laid out as the disc's, and an OpenRAC with or without guest_block.
#include "mod/icon_store.hpp"

#include <cstdio>
#include <map>
#include <numeric>

namespace {

int g_failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); \
            ++g_failures; \
        } \
    } while (0)

// Endako's figures (docs/23): the tightest level seen.
constexpr int kIcons = 90, kFrames = 222, kPalettes = 75, kTextures = 209;
constexpr int kSlots = 32;
constexpr std::uint32_t kPoolStart = 0x1000000, kPoolFree = 9648;
constexpr std::uint32_t kBlocks = 0xA0000, kBlocksSize = 0x5F000;

std::vector<std::uint8_t> g_ram(0x2000000);
std::uint32_t g_block = 0, g_block_size = 0;
int g_side = 16;                          // the stand-ins' size under test
std::uint32_t g_sizes = 0x04040000;       // and its texture entry's log2 sizes

std::uint32_t tables_at() { return orw::rac2::ui().hud_tables; }
std::uint32_t pool_at() { return orw::rac2::ui().hud_pool; }

template <class T>
T rd(std::uint32_t a) {
    T v;
    std::memcpy(&v, &g_ram[a], sizeof v);
    return v;
}
template <class T>
void wr(std::uint32_t a, T v) {
    std::memcpy(&g_ram[a], &v, sizeof v);
}

std::uint32_t hud_alloc(int bytes, int, int, int) {
    const std::uint32_t at = rd<std::uint32_t>(pool_at());
    if (at + static_cast<std::uint32_t>(bytes) > rd<std::uint32_t>(pool_at() + 4)) return 0;
    wr<std::uint32_t>(pool_at(), at + static_cast<std::uint32_t>(bytes));
    return at;
}

// A level load: the game makes its own tables again in the HUD pool.
void load_level() {
    const std::uint32_t g = kPoolStart, elem = g + 0xB4, frames = elem + 8 * kIcons, palettes = frames + 4 * kFrames,
                        textures = palettes + 8 * kPalettes, end = textures + 8 * kTextures;
    wr<std::uint16_t>(g, kIcons);
    wr<std::uint16_t>(g + 2, kFrames);
    const int pal_totals[5] = {10, 60, 65, 70, kPalettes}, tex_totals[5] = {20, 150, 170, 190, kTextures};
    for (std::uint32_t i = 0; i < 5; ++i) {
        wr<std::int32_t>(g + 20 + 4 * i, pal_totals[i]);
        wr<std::int32_t>(g + 52 + 4 * i, tex_totals[i]);
    }
    for (std::uint32_t i = 0; i < kIcons; ++i) {
        wr<std::uint16_t>(elem + 8 * i, static_cast<std::uint16_t>(i + 1 == kIcons ? 0xFFFF : 60000 + i));
        wr<std::uint16_t>(elem + 8 * i + 2, 1);
        wr<std::uint32_t>(elem + 8 * i + 4, i);
    }
    for (std::uint32_t i = 0; i < kFrames; ++i) {
        wr<std::uint16_t>(frames + 4 * i, static_cast<std::uint16_t>(i % kPalettes));
        wr<std::uint16_t>(frames + 4 * i + 2, static_cast<std::uint16_t>(i % kTextures));
    }
    for (std::uint32_t i = 0; i < kPalettes; ++i) wr<std::uint32_t>(palettes + 8 * i, 0x500000 + i * 1024);
    for (std::uint32_t i = 0; i < kTextures; ++i) {
        wr<std::uint32_t>(textures + 8 * i, 0x600000 + i * 1024);
        wr<std::uint32_t>(textures + 8 * i + 4, 0x05050000);
    }
    const std::uint32_t at[5] = {g, elem, frames, textures, palettes};
    for (std::uint32_t i = 0; i < 5; ++i) wr<std::uint32_t>(tables_at() + 4 * i, at[i]);
    wr<std::uint32_t>(pool_at(), end);
    wr<std::uint32_t>(pool_at() + 4, end + kPoolFree);
}

// What the game reads for an icon key: its texels and palette; false when the key is not there.
struct Drawn {
    std::uint32_t palette = 0, texels = 0, sizes = 0;
};
bool find(std::uint32_t key, Drawn* out) {
    const std::uint32_t elem = rd<std::uint32_t>(tables_at() + 4), frames = rd<std::uint32_t>(tables_at() + 8),
                        textures = rd<std::uint32_t>(tables_at() + 12), palettes = rd<std::uint32_t>(tables_at() + 16);
    for (std::uint32_t i = 0; rd<std::uint16_t>(elem + 8 * i) != 0xFFFF; ++i) {
        if (rd<std::uint16_t>(elem + 8 * i) != key) continue;
        const std::uint32_t f = frames + 4 * rd<std::uint32_t>(elem + 8 * i + 4);
        out->palette = rd<std::uint32_t>(palettes + 8u * rd<std::uint16_t>(f));
        out->texels = rd<std::uint32_t>(textures + 8u * rd<std::uint16_t>(f + 2));
        out->sizes = rd<std::uint32_t>(textures + 8u * rd<std::uint16_t>(f + 2) + 4);
        return true;
    }
    return false;
}

struct World {
    openrac_api api{};
    openrac::Mod mod{&api, reinterpret_cast<openrac_mod*>(this)};
    icon_store::Store store;
    std::map<orw::Handle, std::uint32_t> key;  // each weapon's key as told
    std::vector<orw::Handle> order;
    std::uint32_t loads = 1;

    World(int weapons, bool with_block) {
        std::fill(g_ram.begin(), g_ram.end(), std::uint8_t{0});
        g_block = 0;
        g_block_size = 0;
        api.size = sizeof api;
        api.api_minor = with_block ? 43 : 42;
        api.memory = g_ram.data();
        api.relocate_data = [](openrac_gaddr a) { return a; };
        api.function = [](const char* name) -> void* {
            return std::string(name) == orw::rac2::ui().fn_hud_alloc ? reinterpret_cast<void*>(&hud_alloc) : nullptr;
        };
        api.guest_block = [](openrac_mod*, const char*, std::uint32_t size, std::uint32_t) -> openrac_gaddr {
            if (g_block == 0) {
                g_block = kBlocks + 0x40;
                g_block_size = size;
                std::memset(&g_ram[g_block], 0, size);
            }
            return size <= g_block_size ? g_block : 0;
        };
        store.standin = g_side;
        store.installed = [this](orw::Handle h, std::uint32_t k) { key[h] = k; };
        for (int i = 1; i <= weapons; ++i) {
            // A plain square whose opacity tells the weapons apart.
            std::vector<std::uint8_t> px(16 * 16 * 4, static_cast<std::uint8_t>(40 + 5 * i));
            icon_store::Icon icon;
            std::string why;
            CHECK(icon_store::make(px.data(), 16, 16, &icon, &why));
            store.set(static_cast<orw::Handle>(i), icon);
            order.push_back(static_cast<orw::Handle>(i));
        }
        load_level();
    }
    void tick(bool playing = true) { store.tick(mod, loads, playing, 3, order); }

    // The number of weapons whose key leads the game to a picture of its own, 16 by 16.
    int shown() {
        std::map<std::vector<std::uint8_t>, int> pictures;
        for (const auto& [h, k] : key) {
            Drawn d;
            if (k == 0 || !find(k, &d) || d.sizes != g_sizes) continue;
            CHECK(store.handle_of_key(k) == h);
            const std::vector<std::uint8_t> px(&g_ram[d.texels], &g_ram[d.texels] + g_side * g_side);
            CHECK(std::any_of(px.begin(), px.end(), [](std::uint8_t v) { return v != 0; }));
            CHECK(std::any_of(&g_ram[d.palette], &g_ram[d.palette] + 1024, [](std::uint8_t v) { return v != 0; }));
            ++pictures[px];
        }
        return static_cast<int>(pictures.size());
    }
    // The game's own icons still lead to their own pictures.
    bool stock_kept() {
        const std::uint32_t frames = kPoolStart + 0xB4 + 8 * kIcons;
        for (std::uint32_t i = 0; i + 1 < kIcons; ++i) {
            Drawn d;
            if (!find(60000 + i, &d) || d.palette != 0x500000 + rd<std::uint16_t>(frames + 4 * i) * 1024u ||
                d.texels != 0x600000 + rd<std::uint16_t>(frames + 4 * i + 2) * 1024u)
                return false;
        }
        return true;
    }
};

bool in_block(std::uint32_t a) { return a >= g_block && a < g_block + g_block_size; }

// A page and the ring on the tightest level, with the HUD pool left alone, and again on the next level.
void test_block_holds_all() {
    World w(kSlots, true);
    const std::uint32_t pool = rd<std::uint32_t>(pool_at());
    w.tick(false);
    CHECK(rd<std::uint32_t>(tables_at() + 4) == kPoolStart + 0xB4);  // not before play
    w.tick();
    CHECK(w.shown() == kSlots && w.stock_kept());
    CHECK(rd<std::uint32_t>(pool_at()) == pool);
    for (std::uint32_t i = 1; i < 5; ++i) CHECK(in_block(rd<std::uint32_t>(tables_at() + 4 * i)));
    CHECK(g_block + g_block_size <= kBlocks + kBlocksSize);
    CHECK(std::all_of(&g_ram[g_block + g_block_size], &g_ram[g_block + g_block_size] + 4096, [](std::uint8_t v) { return v == 0; }));
    CHECK(rd<std::int32_t>(kPoolStart + 24) == 61 && rd<std::int32_t>(kPoolStart + 56) == 150 + kSlots);

    w.key.clear();
    ++w.loads;
    load_level();
    w.tick(false);
    CHECK(w.key.empty());
    w.tick();
    CHECK(w.shown() == kSlots && w.stock_kept() && rd<std::uint32_t>(pool_at()) == pool);
}

// More weapons than slots: the wanted ones get them, and turning a page swaps them.
void test_swapping() {
    World w(72, true);  // three pages
    int sends = 0;
    w.store.resend_sharp = [&] {
        ++sends;
        std::vector<icon_store::Store::SharpPage> pages;
        w.store.sharp_pages(pages);
        CHECK(pages.size() == static_cast<std::size_t>(kSlots));  // of 72: the port takes 64 at most
    };
    w.tick();
    CHECK(sends == 1 && w.shown() == kSlots && w.key[1] != 0 && w.key[kSlots] != 0 && w.key.count(kSlots + 1) == 0);
    w.tick(false);
    CHECK(sends == 1);  // nothing changed
    std::rotate(w.order.begin(), w.order.begin() + 48, w.order.end());  // the last page first
    w.tick(false);  // in the menu
    CHECK(sends == 2 && w.shown() == kSlots && w.stock_kept());
    for (orw::Handle h = 49; h <= 72; ++h) CHECK(w.key[h] != 0);
    CHECK(w.key[1] != 0 && w.key[8] != 0 && w.key[9] == 0 && w.key[kSlots] == 0);
    std::rotate(w.order.begin(), w.order.begin() + 24, w.order.end());  // and back
    w.tick(false);
    CHECK(w.shown() == kSlots && w.key[24] != 0 && w.key[72] == 0);
}

// Savestates bring back the memory, not what the mod remembers.
void test_savestates() {
    World w(40, true);
    const std::vector<std::uint8_t> before = g_ram;  // before the icons were in
    w.tick();
    const std::vector<std::uint8_t> first = g_ram;
    std::rotate(w.order.begin(), w.order.begin() + 24, w.order.end());
    w.tick();
    g_ram = first;
    w.tick();
    CHECK(w.shown() == kSlots && w.key[40] != 0 && w.stock_kept());
    g_ram = before;
    w.tick();
    CHECK(w.shown() == kSlots && w.key[40] != 0 && w.stock_kept());
    // From another run, whose block sits elsewhere.
    World other(3, true);
    other.tick();
    const std::vector<std::uint8_t> theirs = g_ram;
    const std::uint32_t their_block = g_block, their_size = g_block_size;
    World mine(5, true);
    g_block = kBlocks + 0x20000;
    g_block_size = their_size;
    mine.tick();
    CHECK(mine.shown() == 5);
    g_ram = theirs;
    g_block = their_block;
    mine.tick();
    CHECK(mine.shown() == 5 && mine.stock_kept());
}

// An OpenRAC without guest_block: the HUD pool, as before, as many as fit.
void test_without_block() {
    World w(40, false);
    const std::uint32_t pool = rd<std::uint32_t>(pool_at());
    w.tick();
    const int fit = w.shown();
    CHECK(fit >= 10 && fit < kSlots && w.stock_kept());
    CHECK(rd<std::uint32_t>(pool_at()) > pool && !in_block(rd<std::uint32_t>(tables_at() + 4)));
    std::rotate(w.order.begin(), w.order.begin() + 30, w.order.end());
    w.tick(false);
    CHECK(w.shown() == fit && w.key[31] != 0);
    ++w.loads;
    load_level();
    w.tick();
    CHECK(w.shown() == fit);
}

// The mods' memory is full: the call gives 0, and the HUD pool is used.
void test_block_refused() {
    World w(3, true);
    w.api.guest_block = [](openrac_mod*, const char*, std::uint32_t, std::uint32_t) -> openrac_gaddr { return 0; };
    w.tick();
    CHECK(w.shown() == 3 && w.stock_kept());
}

// The block refuses the bigger stand-ins (or there is none): 16 by 16, as many as fit.
void test_smaller_when_no_room() {
    for (const bool refuse_all : {false, true}) {
        World w(12, true);
        static bool none;
        none = refuse_all;
        w.api.guest_block = [](openrac_mod*, const char*, std::uint32_t size, std::uint32_t) -> openrac_gaddr {
            if (none || size > 30000) return 0;
            g_block = kBlocks;
            g_block_size = size;
            return g_block;
        };
        int sends = 0;
        w.store.resend_sharp = [&] { ++sends; };
        w.tick();
        const std::uint32_t sizes = g_sizes;
        const int side = g_side;
        g_sizes = 0x04040000;
        g_side = 16;
        CHECK(w.store.standin == 16 && sends == 1 && w.shown() == 12 && w.stock_kept());
        CHECK(in_block(rd<std::uint32_t>(tables_at() + 4)) == !refuse_all);
        g_sizes = sizes;
        g_side = side;
    }
}

}  // namespace

int main() {
    for (const auto& [side, sizes] : {std::pair{16, 0x04040000u}, std::pair{32, 0x05050000u}, std::pair{64, 0x06060000u}}) {
        g_side = side;
        g_sizes = sizes;
        test_block_holds_all();
        test_swapping();
        test_savestates();
        if (side > 16) test_smaller_when_no_room();
    }
    g_side = 16;
    g_sizes = 0x04040000;
    test_without_block();
    test_block_refused();
    if (g_failures == 0) std::printf("icon store tests: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
