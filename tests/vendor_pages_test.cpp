// The vendor's pages (0.66.0): the game's own list on page 1, custom weapons from page 2 on, 64
// entries a page, against a made-up vendor in 32 MB of memory. The made-up vendor does what the
// game's does around the list (decomp OpenVendorMenu, VendorPurchaseDialogUpdate and
// UpdatePurchaseMenuAndPreview): builds it, loads the preview of the entry under the cursor, and
// clamps the cursor after a purchase only when a weapon entry is under it.
#include "mod/vendor_native.hpp"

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

namespace vn = vendor_native;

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

struct World {
    openrac_api api{};
    openrac::Mod mod{&api, reinterpret_cast<openrac_mod*>(this)};
    FakeGame game;
    orw::Registry reg;
    orw::rac2::ProxyBackend backend{game, true, "test"};
    vn::Vendor shop;
    int stock = 0;   // the game's own entries: the first two ammo, the rest weapons
    int sounds = 0;
    bool gadgetron = false;  // the vendor that is opened
    std::uint32_t v = orw::rac2::ui().vendor_state;

    // `sold` weapons for sale and `owned` ones whose ammo is sold.
    World(int stock_entries, int sold, int owned, std::int32_t planet = 0,
          const std::function<std::string(int)>& group = nullptr, const std::function<int(int)>& vendor = nullptr) : stock(stock_entries) {
        std::fill(g_ram.begin(), g_ram.end(), std::uint8_t{0});
        api.size = sizeof api;
        api.api_minor = 42;
        api.memory = g_ram.data();
        api.relocate_data = [](openrac_gaddr a) { return a; };
        api.relocate_level_data = [](int, openrac_gaddr a) { return a; };
        api.function = [](const char*) -> void* { return nullptr; };  // no text slots
        for (int i = 1; i <= sold + owned; ++i) {
            orw::WeaponDef d;
            d.id = "orw-test/w" + std::to_string(i);
            d.name = "W" + std::to_string(i);
            d.presentation = 30;
            d.max_ammo = 10;
            d.cooldown_seconds = 1.0f;
            d.price = 100 + i;
            d.vendor_planet = planet;
            if (group) d.page_group = group(i);
            if (vendor) {  // 0 the normal vendors, 1 Gadgetron, 2 both
                d.at_megacorp = vendor(i) != 1;
                d.at_gadgetron = vendor(i) != 0;
            }
            d.ammo_price = i <= owned ? 1 : 0;
            orw::Handle h = orw::kNoWeapon;
            CHECK(reg.register_weapon("orw-test", d, &h) == orw::Result::Ok);
            if (i <= owned) CHECK(reg.grant(h) == orw::Result::Ok);
        }
        reg.close();
        shop.log = [](const std::string&) {};
        shop.move_sound = [this](std::uint32_t) { ++sounds; };
    }
    std::int32_t word(std::uint32_t at) const { return rd<std::int32_t>(v + at); }
    void set(std::uint32_t at, std::int32_t x) { wr<std::int32_t>(v + at, x); }
    int count() const { return word(vn::kCount); }
    int cursor() const { return word(vn::kCursor); }
    std::int32_t item(int i) const { return word(vn::kRows + vn::kRowSize * static_cast<std::uint32_t>(i)); }
    std::int32_t kind(int i) const { return word(vn::kRows + vn::kRowSize * static_cast<std::uint32_t>(i) + 4); }

    void build() {
        shop.before_build(reg, backend);
        for (int i = 0; i < stock; ++i) {
            const std::int32_t row[6] = {i + 1, i < 2 ? 1 : 0, 1000 + i, 3291, 0, 0};
            for (std::uint32_t w = 0; w < 6; ++w) set(vn::kRows + vn::kRowSize * static_cast<std::uint32_t>(i) + 4 * w, row[w]);
        }
        set(vn::kCount, stock);
        shop.build(mod, reg, backend);
    }
    void open() {
        std::fill(&g_ram[v], &g_ram[v] + 0x760, std::uint8_t{0});
        set(vn::kGadgetron, gadgetron ? 1 : 0);
        build();
        set(vn::kCursor, count() / 2);
        wr<std::int32_t>(orw::rac2::ui().game_mode, 5);
        set(vn::kPhase, 1);
        loaded();
    }
    void loaded() {  // the preview's model is in and shown
        set(vn::kModelLoading, 0);
        set(vn::kModelShown, 1);
        set(vn::kModelFade, 2);
    }
    void press(std::uint16_t button) {
        shop.pad(static_cast<std::uint16_t>(~button));
        shop.pad(0xFFFF);
        shop.turn_pages(mod, 0);
    }
    // The purchase of the weapon under the cursor.
    void buy() {
        const orw::Handle h = shop.entry[static_cast<std::size_t>(cursor())];
        CHECK(shop.give(mod, reg, kProxy));
        CHECK(shop.take_bought() == h && shop.take_bought() == orw::kNoWeapon);  // for the game's equip
        build();
        if (kind(cursor()) != 1 && cursor() > count() - 1) set(vn::kCursor, count() - 1);
    }
    bool stock_shown() const {
        if (count() != stock) return false;
        for (int i = 0; i < stock; ++i)
            if (item(i) != i + 1 || word(vn::kRows + vn::kRowSize * static_cast<std::uint32_t>(i) + 8) != 1000 + i || shop.entry[static_cast<std::size_t>(i)])
                return false;
        return true;
    }
};

void test_two_pages() {
    World w(8, 3, 2);
    w.open();
    int page = 0, pages = 0;
    CHECK(w.shop.page_shown(w.mod, &page, &pages) && page == 1 && pages == 2);
    CHECK(w.stock_shown() && w.cursor() == 4);
    w.press(vn::kL2);  // nothing before page 1
    CHECK(w.stock_shown() && w.cursor() == 4 && w.sounds == 0 && w.word(vn::kModelFade) == 2);
    w.set(vn::kCursor, 6);
    w.set(vn::kSlide, 56);
    w.press(vn::kR2);
    CHECK(w.count() == 5 && w.cursor() == 2 && w.sounds == 1);
    CHECK(w.word(vn::kModelFade) == 1 && w.word(vn::kSlide) == 0);  // the game loads the next preview
    for (int i = 0; i < 5; ++i) CHECK(w.item(i) == kProxy && w.kind(i) == (i < 2 ? 1 : 0) && w.shop.entry[static_cast<std::size_t>(i)] == static_cast<orw::Handle>(i + 1));
    std::int32_t price = 0;
    CHECK(w.shop.price(w.mod, w.reg, &price) && price == 103);
    w.loaded();
    w.press(vn::kR2);  // nothing after the last
    CHECK(w.count() == 5 && w.sounds == 1);
    w.set(vn::kCursor, 4);
    w.press(vn::kL2);
    CHECK(w.stock_shown() && w.cursor() == 6);  // back where it was
    CHECK(!w.shop.price(w.mod, w.reg, &price));
    w.loaded();
    w.shop.turn_pages(w.mod, 1);  // the page key
    CHECK(w.count() == 5 && w.cursor() == 4);
}

void test_waits() {
    World w(8, 3, 0);
    w.open();
    w.set(vn::kModelLoading, 1);
    w.press(vn::kR2);
    CHECK(w.stock_shown());  // the game still needs the entry it is loading
    w.loaded();
    w.shop.turn_pages(w.mod, 0);
    CHECK(w.count() == 3 && w.shop.page == 2);
    w.loaded();
    w.set(vn::kDialog, 2);  // the purchase dialog is up
    w.press(vn::kL2);
    CHECK(w.shop.page == 2);
    w.set(vn::kDialog, 0);
    w.shop.turn_pages(w.mod, 0);
    CHECK(w.shop.page == 2);  // and the press is not kept
    w.set(vn::kPhase, 2);  // closing
    w.press(vn::kL2);
    CHECK(w.shop.page == 2);
    w.open();  // the next visit starts on the game's page
    CHECK(w.stock_shown() && w.shop.page == 1);
    w.set(vn::kMode, 3);  // the armour vendor keeps other rows there
    w.press(vn::kR2);
    CHECK(w.stock_shown());
}

void test_page_sizes() {
    { World w(8, 0, 0); w.open(); w.press(vn::kR2); CHECK(w.shop.pages() == 1 && w.stock_shown()); }
    { World w(8, 64, 0); w.open(); CHECK(w.shop.pages() == 2); }
    { World w(64, 65, 0); w.open(); CHECK(w.shop.pages() == 3 && w.stock_shown()); }  // a full first page
    World w(8, 100, 50);
    w.open();
    CHECK(w.shop.pages() == 4);
    std::vector<orw::Handle> seen;
    for (int page = 2; page <= 4; ++page) {
        w.press(vn::kR2);
        w.loaded();
        CHECK(w.shop.page == page && w.count() == (page < 4 ? 64 : 22));
        for (int i = 0; i < w.count(); ++i) {
            const orw::Handle h = w.shop.entry[static_cast<std::size_t>(i)];
            CHECK(w.kind(i) == (h <= 50 ? 1 : 0));
            seen.push_back(h);
        }
        for (int i = w.count(); i < 64; ++i) CHECK(w.shop.entry[static_cast<std::size_t>(i)] == orw::kNoWeapon);
        CHECK(rd<std::int32_t>(w.v + 0x744) == 0);  // nothing past the 64 entries and the count
    }
    CHECK(seen.size() == 150);
    for (std::size_t i = 0; i < seen.size(); ++i) CHECK(seen[i] == i + 1);
}

void test_purchases() {
    World w(8, 65, 0);
    w.open();
    w.press(vn::kR2);
    w.loaded();
    w.press(vn::kR2);
    CHECK(w.shop.page == 3 && w.count() == 1 && w.cursor() == 0);
    w.loaded();
    w.buy();  // the only one on page 3
    CHECK(w.reg.state(65)->owned && w.shop.page == 2 && w.shop.pages() == 2);
    CHECK(w.count() == 64 && w.cursor() == 0);
    w.set(vn::kCursor, 63);
    w.buy();
    CHECK(w.reg.state(64)->owned && w.shop.page == 2 && w.count() == 63 && w.cursor() == 62);

    // The last custom weapon, over a longer first page: the entries past the page are old ones.
    World last(8, 1, 0);
    last.open();
    last.press(vn::kR2);
    last.loaded();
    last.buy();
    CHECK(last.shop.page == 1 && last.shop.pages() == 1 && last.stock_shown() && last.cursor() == 0);

    // A weapon with ammo to sell stays on the page as its ammo.
    World ammo(8, 0, 1);
    ammo.reg.revoke(1);
    ammo.open();
    ammo.press(vn::kR2);
    ammo.loaded();
    CHECK(ammo.kind(0) == 0);
    ammo.buy();
    CHECK(ammo.shop.page == 2 && ammo.count() == 1 && ammo.kind(0) == 1 && ammo.shop.entry[0] == 1);
}

// Rounds bought go to the weapon under the cursor, and turning the page puts ammo[33] back.
void test_ammo() {
    World w(8, 0, 3);
    w.backend.tick(w.reg);
    const std::int32_t before = w.backend.proxy_ammo();
    w.reg.set_ammo(2, 4);
    w.open();
    w.press(vn::kR2);
    w.loaded();
    CHECK(w.cursor() == 1);
    w.shop.update(w.mod, w.reg, w.backend);
    CHECK(w.backend.proxy_ammo() == 4);
    w.backend.set_proxy_ammo(9);
    w.build();
    CHECK(w.reg.state(2)->ammo == 9 && w.shop.page == 2 && w.cursor() == 1);
    w.press(vn::kL2);
    w.shop.update(w.mod, w.reg, w.backend);
    CHECK(w.backend.proxy_ammo() == before && w.reg.state(2)->ammo == 9);
}

// With nothing of the game's to sell, the shop opens on the custom weapons.
void test_empty_stock() {
    World w(0, 3, 0);
    w.open();
    CHECK(w.shop.page == 2 && w.count() == 3 && w.cursor() == 1);
    w.press(vn::kL2);
    CHECK(w.shop.page == 2 && w.count() == 3);
}

// A weapon with a planet is sold from that planet on: a later one visited counts, an earlier one not.
void test_planets() {
    const auto sold = [](std::int32_t planet, std::initializer_list<std::uint32_t> visited) {
        World w(8, 1, 0, planet);
        for (std::uint32_t level : visited) wr<std::uint8_t>(orw::rac2::ui().visited + level, 1);
        w.open();
        return w.shop.pages() == 2;
    };
    CHECK(sold(0, {}));
    CHECK(!sold(4, {}));
    CHECK(!sold(4, {0, 1, 2, 3}));
    CHECK(sold(4, {4}));
    CHECK(sold(4, {2, 19}));  // Barlow skipped
    CHECK(sold(20, {20}));
    CHECK(!sold(20, {19, 21}));
    CHECK(!sold(4, {21, 26}));  // past the story's planets
    CHECK(sold(22, {22}));
    CHECK(!sold(22, {20, 23}));
}

// Page groups: each with its ammo first; the weapons without one on a page of their own.
void test_groups() {
    // Owned, so their ammo is sold: 1 to 4. For sale: 5 to 8.
    World w(8, 4, 4, 0, [](int i) { return i % 4 == 1 ? "RaC3" : i % 4 == 2 ? "rac-3" : i % 4 == 3 ? "My pack" : ""; });
    const auto shows = [&](const std::vector<orw::Handle>& want) {
        if (w.count() != static_cast<int>(want.size())) return false;
        for (std::size_t i = 0; i < want.size(); ++i)
            if (w.shop.entry[i] != want[i] || w.kind(static_cast<int>(i)) != (w.reg.state(want[i])->owned ? 1 : 0)) return false;
        return true;
    };
    int page = 0, pages = 0;
    std::string group = "?";
    w.open();
    CHECK(w.shop.page_shown(w.mod, &page, &pages, &group) && page == 1 && pages == 4 && group.empty());
    w.press(vn::kR2);
    w.loaded();
    CHECK(shows({1, 2, 5, 6}));
    CHECK(w.shop.page_shown(w.mod, &page, &pages, &group) && page == 2 && group == "RaC3");
    w.press(vn::kR2);
    w.loaded();
    CHECK(shows({3, 7}));
    CHECK(w.shop.page_shown(w.mod, &page, &pages, &group) && page == 3 && group == "My pack");
    w.set(vn::kCursor, 1);
    w.buy();  // this one sells no ammo
    CHECK(w.shop.page == 3 && shows({3}));
    w.loaded();
    w.press(vn::kR2);
    CHECK(shows({4, 8}));
    CHECK(w.shop.page_shown(w.mod, &page, &pages, &group) && page == 4 && group.empty());

    // Its ammo is now the first entry of all, but its group keeps its place.
    World two(8, 0, 2, 0, [](int i) { return i == 1 ? "First" : "Second"; });
    two.reg.revoke(1);
    two.reg.revoke(2);
    two.open();
    two.press(vn::kR2);
    two.loaded();
    two.press(vn::kR2);
    two.loaded();
    CHECK(two.shop.entry[0] == 2 && two.kind(0) == 0);
    two.buy();
    CHECK(two.shop.page == 3 && two.shop.entry[0] == 2 && two.kind(0) == 1);
}

// A group with more than a page's entries goes on to the next, which has nothing else on it.
void test_long_group() {
    World w(8, 70, 0, 0, [](int i) { return i <= 65 ? "Big" : i <= 68 ? "Small" : ""; });
    w.open();
    CHECK(w.shop.pages() == 5);
    w.press(vn::kR2);
    w.loaded();
    CHECK(w.count() == 64);
    w.press(vn::kR2);
    w.loaded();
    CHECK(w.count() == 1 && w.shop.entry[0] == 65);
    w.press(vn::kR2);
    w.loaded();
    CHECK(w.count() == 3 && w.shop.entry[0] == 66);
    w.press(vn::kR2);
    CHECK(w.count() == 2 && w.shop.entry[0] == 69);
}

// The Gadgetron vendor sells only the weapons that ask for it; ammo is sold at every vendor.
void test_gadgetron() {
    // 1 (owned) is from Gadgetron and 2 (owned) from the normal vendors; 3 Gadgetron, 4 both, 5 neither asked for.
    World w(8, 3, 2, 0, nullptr, [](int i) { return i == 1 || i == 3 ? 1 : i == 4 ? 2 : 0; });
    const auto shows = [&](const std::vector<orw::Handle>& want) {
        if (w.count() != static_cast<int>(want.size())) return false;
        for (std::size_t i = 0; i < want.size(); ++i)
            if (w.shop.entry[i] != want[i] || w.kind(static_cast<int>(i)) != (w.reg.state(want[i])->owned ? 1 : 0)) return false;
        return true;
    };
    w.open();
    w.press(vn::kR2);
    CHECK(shows({1, 2, 4, 5}));

    w.gadgetron = true;
    w.open();
    w.press(vn::kR2);
    CHECK(shows({1, 2, 3, 4}));
    w.set(vn::kCursor, 2);
    w.buy();
    CHECK(w.reg.state(3)->owned && shows({1, 2, 4}));

    // Free on page 1 is still free after a look at page 2.
    w.open();
    w.set(vn::kRows + 1 * vn::kRowSize + vn::kRowFree, 1);
    w.press(vn::kR2);
    w.loaded();
    CHECK(w.word(vn::kRows + 1 * vn::kRowSize + vn::kRowFree) == 0);
    w.press(vn::kL2);
    CHECK(w.stock_shown() && w.word(vn::kRows + 1 * vn::kRowSize + vn::kRowFree) == 1);

    // A weapon that doesn't say is not at Gadgetron, which then has no second page.
    World plain(8, 1, 0);
    plain.open();
    CHECK(plain.shop.pages() == 2);
    plain.gadgetron = true;
    plain.open();
    CHECK(plain.shop.pages() == 1 && plain.stock_shown());
}

}  // namespace

int main() {
    test_two_pages();
    test_waits();
    test_page_sizes();
    test_purchases();
    test_ammo();
    test_empty_stock();
    test_planets();
    test_groups();
    test_long_group();
    test_gadgetron();
    if (g_failures == 0) std::printf("vendor pages: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
