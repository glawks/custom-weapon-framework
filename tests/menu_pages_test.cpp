// The weapon grid's pages (0.65.0): as many as the owned custom weapons need, on the Weapons screen
// and in the Quick Select editor, against a made-up pause menu in 32 MB of memory.
#include "mod/menu_pages.hpp"

#include "fake_game.hpp"

#include <cstdio>

namespace {

int g_failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); \
            ++g_failures; \
        } \
    } while (0)

using menu_pages::Pages;
using menu_pages::kCells;

std::vector<std::uint8_t> g_ram(0x2000000);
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
constexpr std::uint32_t kArena = 0x1000000;

struct World {
    openrac_api api{};
    openrac::Mod mod{&api, reinterpret_cast<openrac_mod*>(this)};
    FakeGame game;
    orw::Registry reg;
    orw::rac2::ProxyBackend backend{game, true, "test"};
    Pages pages;
    std::vector<std::uint8_t> stock;
    int unbinds = 0;

    World(int weapons, int owned, const std::function<std::string(int)>& group = nullptr) {
        std::fill(g_ram.begin(), g_ram.end(), std::uint8_t{0});
        api.size = sizeof api;
        api.api_minor = 42;
        api.memory = g_ram.data();
        api.relocate_data = [](openrac_gaddr a) { return a; };
        api.input = []() -> const openrac_input* {
            static const openrac_input none{};
            return &none;
        };
        for (int i = 1; i <= weapons; ++i) {
            orw::WeaponDef d;
            d.id = "orw-test/w" + std::to_string(i);
            d.name = "W" + std::to_string(i);
            d.presentation = 30;
            d.max_ammo = 10;
            d.cooldown_seconds = 1.0f;
            if (group) d.page_group = group(i);
            orw::Handle h = orw::kNoWeapon;
            CHECK(reg.register_weapon("orw-test", d, &h) == orw::Result::Ok);
            if (i <= owned) CHECK(reg.grant(h) == orw::Result::Ok);
        }
        reg.close();
        const auto& u = orw::rac2::ui();
        wr<std::int32_t>(u.game_mode, 3);
        wr<std::int32_t>(u.pause_state + 4, 1);
        wr<std::uint32_t>(u.arena_ptr, kArena);
        for (std::uint32_t j = 0; j < kCells; ++j) {
            wr<std::uint32_t>(u.weapons_grid + 10 * j, 7);
            wr<std::uint16_t>(u.weapons_grid + 10 * j + 6, menu_pages::kStock[j]);
        }
        stock.assign(&g_ram[u.weapons_grid], &g_ram[u.weapons_grid] + kCells * 10);
        pages.log = [](const std::string&) {};
        pages.unbind_menu = [this] { ++unbinds; };
        open(Pages::kWeapons);
    }
    void open(Pages::Screen s) {
        const auto& u = orw::rac2::ui();
        wr<std::uint32_t>(u.pause_state + 20, s == Pages::kWeapons ? u.weapons_page : s == Pages::kEditor ? u.editor_page : 0);
    }
    void press(std::uint16_t button) {
        pages.pressed = button;
        pages.tick_pages(mod, reg, backend);
    }
    // The page shows custom weapons `first` to `last` from its first cell on, and nothing after.
    bool holds(int first, int last) {
        for (int j = 0; j < kCells; ++j) {
            const int want = first + j <= last ? first + j : 0;
            if (pages.cell[static_cast<std::size_t>(j)] != static_cast<orw::Handle>(want)) return false;
            if (rd<std::uint16_t>(orw::rac2::ui().weapons_grid + 10u * static_cast<std::uint32_t>(j) + 6) != (want ? 33 : 0)) return false;
        }
        return true;
    }
    bool stock_back() { return !pages.on && pages.page == 1 && std::memcmp(stock.data(), &g_ram[orw::rac2::ui().weapons_grid], stock.size()) == 0; }
};

using menu_pages::kL2;
using menu_pages::kR2;

void test_page_count() {
    const auto pages = [](int owned) { return 1 + Pages::custom_pages(World(50, owned).reg).size(); };
    CHECK(pages(0) == 1);
    CHECK(pages(1) == 2 && pages(24) == 2);
    CHECK(pages(25) == 3 && pages(48) == 3);
    CHECK(pages(49) == 4);
}

// Weapons 1 to 30 by turns in RaC3 (spelled two ways), none and a pack; only owned ones take room.
void test_groups(Pages::Screen screen) {
    World w(30, 30, [](int i) { return i % 3 == 1 ? (i == 1 ? "RaC3" : "rac 3") : i % 3 == 2 ? "" : "My pack"; });
    w.open(screen);
    const auto shows = [&](std::vector<orw::Handle> want) {
        want.resize(kCells);
        return std::equal(want.begin(), want.end(), w.pages.cell.begin());
    };
    w.press(kR2);
    CHECK(w.pages.page == 2 && w.pages.group == "RaC3");
    CHECK(shows({1, 4, 7, 10, 13, 16, 19, 22, 25, 28}));
    w.press(kR2);
    CHECK(w.pages.page == 3 && w.pages.group == "My pack" && shows({3, 6, 9, 12, 15, 18, 21, 24, 27, 30}));
    w.press(kR2);
    CHECK(w.pages.page == 4 && w.pages.group.empty() && shows({2, 5, 8, 11, 14, 17, 20, 23, 26, 29}));
    w.press(kR2);
    CHECK(w.pages.page == 4);
    w.press(kL2);
    w.press(kL2);
    w.press(kL2);
    CHECK(w.stock_back() && w.pages.group.empty());
    for (orw::Handle h = 1; h <= 30; h += 3) w.reg.revoke(h);  // no RaC3 weapon left: no page for it
    w.press(kR2);
    CHECK(w.pages.page == 2 && w.pages.group == "My pack" && shows({3, 6, 9, 12, 15, 18, 21, 24, 27, 30}));
}

void test_one_page() {
    World w(30, 24);  // only the owned ones count
    w.press(kR2);
    CHECK(w.pages.page == 2 && w.holds(1, 24));
    w.press(kR2);  // no page after it
    CHECK(w.pages.page == 2 && w.holds(1, 24));
    w.press(kL2);
    CHECK(w.stock_back());
    w.press(kL2);
    CHECK(w.stock_back());
}

void test_more_pages(Pages::Screen screen) {
    World w(60, 53);
    w.open(screen);
    w.press(kR2);
    CHECK(w.holds(1, 24));
    w.press(kR2);
    CHECK(w.pages.page == 3 && w.holds(25, 48));
    w.press(kR2);
    CHECK(w.pages.page == 4 && w.holds(49, 53));
    w.press(kR2);
    CHECK(w.pages.page == 4 && w.holds(49, 53) && w.unbinds == 0);
    w.press(kL2);
    CHECK(w.pages.page == 3 && w.holds(25, 48));
    std::vector<orw::Handle> icons;
    w.pages.shown_weapons(screen, icons);
    CHECK(icons.size() == 24 && icons.front() == 25);
    w.press(kL2);
    w.press(kL2);
    CHECK(w.stock_back() && w.unbinds == 1);
}

// Leaving the screen from a later page gives the game its grid back, and it opens on page 2 again.
void test_leaving() {
    World w(60, 53);
    w.press(kR2);
    w.press(kR2);
    w.open(Pages::kEditor);
    w.press(0);
    CHECK(w.stock_back());
    w.press(kR2);
    CHECK(w.pages.page == 2 && w.holds(1, 24));
}

void test_fewer_weapons_while_shown() {
    World w(30, 30);
    w.press(kR2);
    w.press(kR2);
    CHECK(w.pages.page == 3 && w.holds(25, 30));
    for (orw::Handle h = 20; h <= 30; ++h) CHECK(w.reg.revoke(h) == orw::Result::Ok);
    w.press(kR2);
    CHECK(w.pages.page == 2 && w.holds(1, 19));
}

// The cells that aren't in hand are drawn as another item, with nothing of the game's left changed.
void test_unlit_cells() {
    World w(30, 30);
    w.pages.set_item_ammo = [&](int id, std::int32_t a) { w.backend.set_item_ammo(id, a); };
    w.pages.set_item_row_u32 = [&](int id, std::uint32_t o, std::uint32_t v) { w.backend.set_item_row_u32(id, o, v); };
    const auto& disc = *orw::rac2::g_current_disc;
    const auto weapon = [&](int id, bool owned, std::int32_t ammo, std::uint32_t next_level) {
        w.game.set_row_u32(id, 0x88, 5);
        w.game.set_row_u32(id, 0x6C, next_level);
        w.game.set_ammo(id, ammo);
        wr<std::uint8_t>(disc.owned + static_cast<std::uint32_t>(id), owned ? 1 : 0);
    };
    // Draws cell 3 unlit: the item it stood in as. The game must see no red backdrop unless `red`, and
    // an XP row; everything is as it was afterwards.
    const auto draws_as = [&](bool red) {
        const std::uint32_t at = orw::rac2::ui().weapons_grid + 36;
        const auto ammo = w.game.m_ammo;
        std::array<std::uint32_t, 56> next{};
        for (int i = 0; i < 56; ++i) next[static_cast<std::size_t>(i)] = w.game.row_u32(i, 0x6C);
        w.pages.unlight(w.mod, w.backend, 3, red);
        const int x = rd<std::uint16_t>(at);
        CHECK((w.game.ammo(x) == 0) == red);
        CHECK(w.game.row_u32(x, 0x6C) > 0);
        w.pages.unswap(w.mod);
        CHECK(rd<std::uint16_t>(at) == 33 && ammo == w.game.m_ammo);
        for (int i = 0; i < 56; ++i) CHECK(next[static_cast<std::size_t>(i)] == w.game.row_u32(i, 0x6C));
        return x;
    };
    w.game.player_selects(33);
    w.press(kR2);
    weapon(12, true, 40, 0);
    weapon(14, true, 0, 100);
    weapon(16, true, 25, 100);
    weapon(17, false, 0, 100);
    CHECK(draws_as(false) == 17 && draws_as(true) == 17);  // one not owned, as before
    weapon(17, true, 30, 100);
    CHECK(draws_as(false) == 16 && draws_as(true) == 14);  // all owned: one that fits as it is
    w.game.player_selects(16);
    CHECK(draws_as(false) == 17);  // never the item in hand
    w.game.player_selects(33);
    for (int id : {12, 14, 16, 17}) weapon(id, true, 9, 0);
    draws_as(false);  // all at their top level, none empty
    draws_as(true);
}

void test_page_line() {
    menu_pages::Snapshot s;
    s.pages = 2;
    CHECK(Pages::page_line(s) == "Page 1/2 >  R2");
    s.page = 2;
    CHECK(Pages::page_line(s) == "L2  < Page 2/2");
    s.pages = 3;
    CHECK(Pages::page_line(s) == "L2  < Page 2/3 >  R2");
    s.group = "RaC3";
    CHECK(Pages::page_line(s) == "L2  < Page 2/3: RaC3 >  R2");
}

}  // namespace

int main() {
    test_page_count();
    test_one_page();
    test_more_pages(Pages::kWeapons);
    test_more_pages(Pages::kEditor);
    test_groups(Pages::kWeapons);
    test_groups(Pages::kEditor);
    test_leaving();
    test_fewer_weapons_while_shown();
    test_unlit_cells();
    test_page_line();
    if (g_failures == 0) std::printf("menu page tests: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
