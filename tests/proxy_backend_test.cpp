// Host unit tests for the RaC2 proxy backend's logic (src/backend/rac2/proxy_backend.cpp) over a
// fake game. The fake models only what the backend relies on, as the decomp describes it:
//  - Item_Equip makes a request that the hero's update carries out on the next game tick;
//  - a level start reloads every record row and puts the wrench in hand when the item in hand
//    has an inactive row (L00_002A3B88);
//  - the game's Weapon_TakeAmmo takes rounds from the ammo array.
// What the real game does beyond that (the held moby, the HUD) is for the in-game test.
#include "backend/rac2/discs.hpp"
#include "backend/rac2/proxy_backend.hpp"

#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <map>
#include <vector>

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        ++g_checks;                                                                 \
        if (!(cond)) {                                                              \
            ++g_failures;                                                           \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
        }                                                                           \
    } while (0)

using namespace orw;
using orw::rac2::ProxyBackend;
namespace rec = orw::rac2::record;

constexpr int kProxy = ProxyBackend::kProxyId;

class FakeGame final : public rac2::Engine {
public:
    FakeGame() { load_level(0); }

    // ---- the game's side ----
    void load_level(int level) {
        m_level = level;
        ++m_loads;
        m_held_hidden = false;  // the held moby is made again with the level
        m_prop_visible = false; // props go with the level
        m_attached = -1;
        for (int row = 0; row < rac2::kRecordRows; ++row) disc_row(row, m_rows[row]);
        // The level start: an item in hand whose row is inactive is swapped for the wrench.
        if (m_hand != 0 && u32(m_hand, rec::kExists) == 0) m_hand = 10;
        m_pending = -1;
    }
    // One game tick: the hero's update carries out the last equip request.
    void step() {
        if (m_pending >= 0 && !m_refuse_equip) {
            m_hand = m_pending;
            ++m_equips_done;
        }
        m_pending = -1;
    }
    // The game's Weapon_TakeAmmo for the item in hand.
    void shoot(int rounds) { m_ammo[m_hand] -= rounds; }
    void player_selects(int id) {
        m_hand = id;
        ++m_equips_done;
    }

    int equips = 0;
    std::vector<int> equip_log;
    bool m_refuse_equip = false;

    // ---- Engine ----
    int level() const override { return m_level; }
    int hand() const override { return m_hand; }
    int held_class() const override { return static_cast<int>(u32(m_hand, rec::kClass)); }
    bool row_ready(int) const override { return m_level >= 0; }
    std::uint32_t table_u32(int row, std::uint32_t off) const override { return u32(row, off); }
    std::uint16_t table_u16(int row, std::uint32_t off) const override { return u16(row, off); }
    void copy_table_row(int row, int to) override { m_rows[to] = m_rows[row]; }
    std::uint32_t row_u32(int id, std::uint32_t off) const override { return u32(id, off); }
    void set_row_u32(int id, std::uint32_t off, std::uint32_t v) override { std::memcpy(&m_rows[id][off], &v, 4); }
    void set_row_u16(int id, std::uint32_t off, std::uint16_t v) override { std::memcpy(&m_rows[id][off], &v, 2); }
    bool owned(int id) const override { return m_owned[id] != 0; }
    void set_owned(int id, bool o) override { m_owned[id] = o ? 1 : 0; }
    std::int32_t ammo(int id) const override { return m_ammo[id]; }
    void set_ammo(int id, std::int32_t a) override { m_ammo[id] = a; }
    int equip_slot(int slot) const override { return slot == 0 ? m_hand : m_slots[slot]; }
    void set_equip_slot(int slot, int id) override { (slot == 0 ? m_hand : m_slots[slot]) = id; }
    std::array<int, 7> m_slots{};
    int quick_slot(int slot) const override { return m_quick[slot]; }
    void set_quick_slot(int slot, int id) override { m_quick[slot] = id; }
    std::array<int, 8> m_quick{};
    int wheel_selection() const override { return m_wheel; }
    int m_wheel = -1;
    int wheel_close_stamp() const override { return m_stamp; }
    int m_stamp = -1;
    bool quick_icon(int slot, int* item, std::uint32_t* icon) const override {
        *item = m_quick[slot];
        *icon = m_icon[slot];
        return true;
    }
    void set_quick_icon(int slot, std::uint32_t icon) override { m_icon[slot] = icon; }
    std::array<std::uint32_t, 8> m_icon{};
    std::int32_t xp(int id) const override { return m_xp[id]; }
    void set_xp(int id, std::int32_t x) override { m_xp[id] = x; }
    int equip(int id) override {
        ++equips;
        equip_log.push_back(id);
        m_pending = id;
        return m_refuse_equip ? 0 : 1;
    }
    // Props: one per load; the held moby changes with each equip.
    std::uint32_t loads() const override { return m_loads; }
    std::uint32_t held_moby() const override { return m_hand == 0 ? 0 : 0x400000u + static_cast<std::uint32_t>(m_equips_done) * 0x100u; }
    int prop_create(const std::string& path) override {
        ++prop_creates;
        if (m_refuse_prop || path.empty()) return -1;
        m_models[m_next_prop] = path;
        return m_next_prop++;
    }
    bool prop_attach_hand(int prop, const float offset[16]) override {
        ++prop_attaches;
        if (m_refuse_attach) return false;
        m_attached = prop;
        m_last_scale = offset[0];
        m_last_model = m_models[prop];
        return true;
    }
    void prop_hide(int prop, bool hidden) override { if (prop == m_attached) m_prop_visible = !hidden; }
    bool hide_held(bool hidden) override { m_held_hidden = hidden; return true; }
    std::uint32_t m_loads = 1;
    int m_equips_done = 0;
    int m_next_prop = 0;
    int m_attached = -1;
    bool m_prop_visible = false;
    bool m_held_hidden = false;
    bool m_refuse_prop = false;
    bool m_refuse_attach = false;
    float m_last_scale = 0.0f;
    std::map<int, std::string> m_models;
    std::string m_last_model;
    int prop_creates = 0;
    int prop_attaches = 0;

    void log(const std::string& line) override { if (m_verbose) std::printf("  log: %s\n", line.c_str()); }

    std::uint32_t u32(int id, std::uint32_t off) const {
        std::uint32_t v;
        std::memcpy(&v, &m_rows[id][off], 4);
        return v;
    }
    std::uint16_t u16(int id, std::uint32_t off) const {
        std::uint16_t v;
        std::memcpy(&v, &m_rows[id][off], 2);
        return v;
    }

    std::array<std::uint8_t, rac2::kRecordSize> row(int id) const { return m_rows[id]; }

    int m_hand = 10;
    std::array<std::int32_t, 64> m_ammo{};
    std::array<std::int32_t, 64> m_xp{};
    std::array<std::uint8_t, 64> m_owned{};
    bool m_verbose = false;

private:
    // What the disc's level data holds: real weapons active with a class; 33 inactive, class 2076.
    static void disc_row(int id, std::array<std::uint8_t, rac2::kRecordSize>& row) {
        row.fill(0);
        auto put32 = [&](std::uint32_t off, std::uint32_t v) { std::memcpy(&row[off], &v, 4); };
        auto put16 = [&](std::uint32_t off, std::uint16_t v) { std::memcpy(&row[off], &v, 2); };
        switch (id) {
        case 30: put32(rec::kExists, 1); put32(rec::kClass, 1490); put16(rec::kNext, 60); put16(rec::kAmmoMax, 200); break;
        case 60: put32(rec::kExists, 1); put32(rec::kClass, 1490); put16(rec::kPrev, 30); put16(rec::kAmmoMax, 220); break;
        case 42: put32(rec::kExists, 1); put32(rec::kClass, 3299); put16(rec::kNext, 71); put16(rec::kAmmoMax, 8); break;
        case 71: put32(rec::kExists, 1); put32(rec::kClass, 3299); put16(rec::kNext, 72); put16(rec::kPrev, 42); break;
        case 72: put32(rec::kExists, 1); put32(rec::kClass, 4100); put16(rec::kPrev, 71); break;
        case 10: put32(rec::kExists, 1); put32(rec::kClass, 71); break;
        case 12: put32(rec::kExists, 1); put32(rec::kClass, 192); break;
        case kProxy: put32(rec::kClass, 2076); put32(rec::kDamage, 0x40400000); break;
        default: break;
        }
        if (id != kProxy && row[rec::kExists] != 0) put16(0x3C, static_cast<std::uint16_t>(1000 + id));  // icon
    }

    int m_level = 0;
    int m_pending = -1;
    // Indexed by table row; item id == row for the first versions (the fake never upgrades).
    std::array<std::array<std::uint8_t, rac2::kRecordSize>, rac2::kRecordRows> m_rows{};
};

WeaponDef def_a() {
    WeaponDef d;
    d.id = "orw-test/a";
    d.name = "A";
    d.presentation = 30;
    d.max_ammo = 120;
    d.starting_ammo = 120;
    d.cooldown_seconds = 0.15f;
    return d;
}

WeaponDef def_b() {
    WeaponDef d;
    d.id = "orw-test/b";
    d.name = "B";
    d.presentation = 42;
    d.max_ammo = 12;
    d.starting_ammo = 12;
    d.cooldown_seconds = 1.0f;
    return d;
}

struct Fixture {
    FakeGame game;
    Registry reg;
    ProxyBackend backend{game, true, "test"};
    Handle a = kNoWeapon, b = kNoWeapon;

    explicit Fixture(bool close_now = true) {
        reg.register_weapon("orw-test", def_a(), &a);
        reg.register_weapon("orw-test", def_b(), &b);
        if (close_now) reg.close();
        reg.grant(a);
        reg.grant(b);
    }
    // A game tick, then the mod's tick after it.
    void tick(int n = 1) {
        for (int i = 0; i < n; ++i) {
            game.step();
            reg.tick(1.0f / 60.0f);
            backend.tick(reg);
        }
    }
    // A shot: the hook's before, the game's take, the hook's after.
    void shoot() {
        backend.before_take_ammo(reg, -1);
        game.shoot(1);
        backend.after_take_ammo(reg, -1);
    }
};

void test_disabled_backend_does_nothing() {
    FakeGame game;
    Registry reg;
    Handle a;
    reg.register_weapon("orw-test", def_a(), &a);
    reg.grant(a);
    ProxyBackend backend(game, false, "off");
    CHECK(!backend.ready());
    CHECK(backend.request_hand(reg, a) == Result::NotAvailable);
    backend.tick(reg);
    CHECK(game.equips == 0);
    CHECK(!game.owned(kProxy));
    CHECK(game.u32(kProxy, rec::kClass) == 2076);
    CHECK(!backend.block_level_up(reg, kProxy));
    CHECK(!backend.fire_blocked(reg));
}

void test_bind_from_wrench() {
    Fixture f;
    f.tick();
    CHECK(f.backend.ready());
    CHECK(f.backend.request_hand(f.reg, f.a) == Result::Ok);
    // The row is the Lancer's, inactive, unlinked, with A's capacity.
    CHECK(f.game.u32(kProxy, rec::kClass) == 1490);
    CHECK(f.game.u32(kProxy, rec::kExists) == 0);
    CHECK(f.game.u16(kProxy, rec::kNext) == 0);
    CHECK(f.game.u16(kProxy, rec::kAmmoMax) == 120);
    CHECK(f.game.u16(kProxy, rec::kAmmoStart) == 120);
    CHECK(f.game.u32(kProxy, rec::kDamage) == 0);  // the borrowed row's own bytes are gone
    // No other row changed.
    CHECK(f.game.u32(30, rec::kExists) == 1);
    CHECK(f.game.u16(30, rec::kNext) == 60);
    CHECK(f.game.u16(30, rec::kAmmoMax) == 200);
    CHECK(f.game.owned(kProxy));
    CHECK(f.game.ammo(kProxy) == 120);
    CHECK(f.game.equip_log.back() == kProxy);
    CHECK(f.backend.switching());
    CHECK(f.reg.active() == kNoWeapon);
    f.tick();
    CHECK(f.game.hand() == kProxy);
    CHECK(!f.backend.switching());
    CHECK(f.reg.active() == f.a);
    CHECK(f.backend.in_hand() == f.a);
    CHECK(f.backend.bound() == f.a);
}

void test_switch_goes_through_the_wrench() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    CHECK(f.reg.active() == f.a);
    f.game.equip_log.clear();
    CHECK(f.backend.request_hand(f.reg, f.b) == Result::Ok);
    CHECK(f.game.equip_log.size() == 1 && f.game.equip_log[0] == 10);
    CHECK(f.game.u32(kProxy, rec::kClass) == 1490);  // not swapped while the proxy is in hand
    f.tick();  // hand -> wrench; the backend then prepares B's row and equips the proxy
    CHECK(f.game.hand() == 10);
    CHECK(f.game.u32(kProxy, rec::kClass) == 3299);
    CHECK(f.game.u16(kProxy, rec::kAmmoMax) == 12);
    CHECK(f.game.equip_log.back() == kProxy);
    f.tick();
    CHECK(f.game.hand() == kProxy);
    CHECK(f.reg.active() == f.b);
    CHECK(f.game.ammo(kProxy) == 12);
}

void test_ammo_and_cooldown_are_per_weapon() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.shoot();
    CHECK(f.reg.state(f.a)->ammo == 119);
    CHECK(f.game.ammo(kProxy) == 119);
    CHECK(f.backend.fire_blocked(f.reg));  // 0.15 s cooldown
    f.tick(8);  // 0.133 s
    CHECK(f.backend.fire_blocked(f.reg));
    f.tick(2);  // 0.167 s
    CHECK(!f.backend.fire_blocked(f.reg));
    f.shoot();
    f.shoot();  // a shot inside the cooldown is not charged to the weapon
    CHECK(f.reg.state(f.a)->ammo == 118);
    CHECK(f.game.ammo(kProxy) == 118);
    CHECK(f.reg.state(f.a)->shots == 2);

    // Switch to B and back: each keeps its own ammo.
    f.backend.request_hand(f.reg, f.b);
    f.tick(2);
    CHECK(f.reg.active() == f.b);
    CHECK(f.game.ammo(kProxy) == 12);
    f.shoot();
    CHECK(f.reg.state(f.b)->ammo == 11);
    f.backend.request_hand(f.reg, f.a);
    f.tick(2);
    CHECK(f.reg.active() == f.a);
    CHECK(f.game.ammo(kProxy) == 118);
    CHECK(f.reg.state(f.b)->ammo == 11);

    // Out of ammo: fire is held up.
    f.reg.set_ammo(f.a, 0);
    f.tick();
    CHECK(f.game.ammo(kProxy) == 0);
    CHECK(f.backend.fire_blocked(f.reg));
    // The proxy gathers no experience.
    f.game.set_xp(kProxy, 500);
    f.tick();
    CHECK(f.game.xp(kProxy) == 0);
}

// 0.55.1: rounds the game adds to ammo[33] itself (a crate pickup) go to the bound weapon.
void test_game_ammo_pickup_credits_the_bound_weapon() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.reg.set_ammo(f.a, 100);
    f.tick();
    CHECK(f.game.ammo(kProxy) == 100);
    f.game.set_ammo(kProxy, 105);  // the game collects a pickup
    CHECK(f.backend.credit_game_ammo(f.reg) == 5);
    f.tick();
    CHECK(f.reg.state(f.a)->ammo == 105);
    CHECK(f.game.ammo(kProxy) == 105);
    CHECK(f.backend.credit_game_ammo(f.reg) == 0);  // nothing new
    // 0.55.2: the game serializes its save data between the pickup and the mod's tick.
    f.game.set_ammo(kProxy, 106);
    f.backend.before_game_save(f.reg);
    f.backend.after_game_save(f.reg);
    CHECK(f.reg.state(f.a)->ammo == 106);
    CHECK(f.game.ammo(kProxy) == 106);
    // And a shot in the same tick.
    f.tick(20);
    f.game.set_ammo(kProxy, 107);
    f.shoot();
    CHECK(f.reg.state(f.a)->ammo == 106);
    // Clamped to the weapon's cap.
    f.game.set_ammo(kProxy, 200);
    CHECK(f.backend.credit_game_ammo(f.reg) == 14);
    f.tick();
    CHECK(f.reg.state(f.a)->ammo == 120);
    CHECK(f.game.ammo(kProxy) == 120);
    // Another mod's write (a menu showing a weapon) is not a pickup.
    f.backend.set_proxy_ammo(7);
    f.game.set_ammo(kProxy, 9);
    CHECK(f.backend.credit_game_ammo(f.reg) == 0);
    f.tick();
    CHECK(f.reg.state(f.a)->ammo == 120);
    // 0.56.0: a pickup made for B (not in hand) gives B its rounds; A keeps its count.
    f.backend.set_ammo_debug(0);
    f.tick();
    f.reg.set_ammo(f.b, 5);
    int asks = 0;
    f.backend.set_pickup_target([&](std::int32_t* amount) {
        if (asks++ > 0) return orw::kNoWeapon;
        *amount = 3;
        return f.b;
    });
    const std::int32_t a_before = f.reg.state(f.a)->ammo;
    f.game.set_ammo(kProxy, f.game.ammo(kProxy) + 3);
    CHECK(f.backend.credit_game_ammo(f.reg) == 3);
    CHECK(f.reg.state(f.b)->ammo == 8);
    CHECK(f.reg.state(f.a)->ammo == a_before);
    CHECK(f.game.ammo(kProxy) == a_before);
    f.backend.set_pickup_target(nullptr);
    f.reg.set_ammo(f.b, 12);
    // Nor a weapon switch: B's count is written for B.
    f.backend.request_hand(f.reg, f.b);
    f.tick(2);
    CHECK(f.backend.credit_game_ammo(f.reg) == 0);
    CHECK(f.reg.state(f.b)->ammo == 12);
}

void test_other_ammo_untouched() {
    Fixture f;
    f.game.set_ammo(30, 77);
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.backend.before_take_ammo(f.reg, 30);  // a shot of the real Lancer
    f.backend.after_take_ammo(f.reg, 30);
    CHECK(f.reg.state(f.a)->ammo == 120);
    CHECK(f.game.ammo(30) == 77);
}

void test_level_start_puts_the_weapon_back() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.shoot();
    f.game.load_level(1);  // also what a death does: the same level loaded again
    f.backend.level_loaded();
    CHECK(f.game.hand() == 10);  // the game swapped the inactive proxy for the wrench
    CHECK(f.game.u32(kProxy, rec::kClass) == 2076);
    f.tick();
    CHECK(f.game.u32(kProxy, rec::kClass) == 1490);  // prepared again from this level's Lancer row
    CHECK(f.reg.active() == kNoWeapon);
    f.tick(ProxyBackend::kRestoreDelayTicks);
    f.tick();
    CHECK(f.game.hand() == kProxy);
    CHECK(f.reg.active() == f.a);
    CHECK(f.game.ammo(kProxy) == 119);
}

// 0.63.1: a save loaded with 33 in hand, paused before the weapon is put back: page 2 needs a filled
// row, and the restore must go on as if the page had never been open.
void test_menu_page_with_an_unbound_proxy_in_hand() {
    Fixture f;
    f.game.m_hand = kProxy;
    f.tick();
    CHECK(f.backend.bound() == kNoWeapon);
    const auto before = f.game.row(kProxy);
    CHECK(f.backend.bind_for_menu(f.reg, f.a));
    CHECK(f.game.u16(kProxy, rec::kAmmoMax) == 200);  // the Lancer's row, so its picture, name and ammo words
    CHECK(f.game.u32(kProxy, rec::kClass) == 2076);   // still what is in hand
    CHECK(f.game.owned(kProxy));
    CHECK(f.backend.bound() == kNoWeapon);
    f.tick(3);
    CHECK(f.game.u16(kProxy, rec::kAmmoMax) == 200);
    f.backend.unbind_menu();
    CHECK(f.game.row(kProxy) == before);
    CHECK(!f.game.owned(kProxy));
    // Mid-switch: the page opens and closes while the wrench step waits, and the switch still works.
    f.game.m_refuse_equip = true;
    CHECK(f.backend.request_hand(f.reg, f.b) == Result::Ok);
    CHECK(f.backend.pending() == f.b);
    CHECK(f.backend.bind_for_menu(f.reg, f.a));
    CHECK(f.game.u16(kProxy, rec::kAmmoMax) == 200);
    f.tick(2);
    f.game.m_refuse_equip = false;
    f.tick(30);
    CHECK(f.reg.active() == f.b && f.backend.bound() == f.b);
    CHECK(f.game.u32(kProxy, rec::kClass) == 3299);
    f.backend.unbind_menu();  // bound for real since: nothing is put back
    CHECK(f.game.u32(kProxy, rec::kClass) == 3299);
    // A level load while the page is open: the new level's row is left alone.
    Fixture g;
    g.game.m_hand = kProxy;
    g.tick();
    CHECK(g.backend.bind_for_menu(g.reg, g.a));
    g.game.load_level(1);
    const auto fresh = g.game.row(kProxy);
    g.backend.unbind_menu();
    CHECK(g.game.row(kProxy) == fresh);
}

void test_flight_through_the_ship_level() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.shoot();
    // The ship level: the hand holds the ship's weapon (46 in the probe's log).
    f.game.load_level(25);
    f.backend.level_loaded();
    f.game.player_selects(46);
    f.tick(ProxyBackend::kRestoreDelayTicks + 20);
    CHECK(f.game.equip_log.back() == kProxy);  // nothing asked on the ship level
    CHECK(f.backend.bound() == f.a);            // and the binding is kept
    CHECK(f.reg.active() == kNoWeapon);
    // The new planet: the game puts the last weapon, the proxy, back in hand itself.
    f.game.load_level(4);
    f.backend.level_loaded();
    f.game.player_selects(kProxy);
    f.tick();
    CHECK(f.game.u32(kProxy, rec::kClass) == 1490);
    f.tick(ProxyBackend::kRestoreDelayTicks + 1);
    CHECK(f.reg.active() == f.a);
    CHECK(f.backend.in_hand() == f.a);
    CHECK(f.game.ammo(kProxy) == 119);
    CHECK(!f.backend.fire_blocked(f.reg));
    // Or the wrench: then it is equipped as after a death.
    f.game.load_level(25);
    f.backend.level_loaded();
    f.game.player_selects(46);
    f.tick(ProxyBackend::kRestoreDelayTicks + 5);
    f.game.load_level(3);
    f.backend.level_loaded();
    f.game.player_selects(10);
    f.tick(ProxyBackend::kRestoreDelayTicks + 3);
    CHECK(f.game.hand() == kProxy);
    CHECK(f.reg.active() == f.a);
}

void test_game_puts_the_proxy_back() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.game.player_selects(12);
    f.tick();
    CHECK(f.reg.active() == kNoWeapon);
    f.game.player_selects(kProxy);  // only the game can do this
    f.tick();
    CHECK(f.reg.active() == f.a);
}

void test_adopting_an_empty_weapon_logs_once() {
    Fixture f;
    int lines = 0;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.game.player_selects(12);
    f.tick();
    f.reg.set_ammo(f.a, 0);
    f.game.player_selects(kProxy);
    const int before = f.game.equips;
    f.tick(20);
    (void)lines;
    CHECK(f.reg.active() == kNoWeapon);  // refused (no ammo), and not asked again every tick
    CHECK(f.game.equips == before);
}

void test_row_repaired_if_reloaded() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    // Something reloads the row without a level change.
    f.game.set_row_u32(kProxy, rec::kClass, 2076);
    f.tick();
    CHECK(f.game.u32(kProxy, rec::kClass) == 1490);
}

void test_player_switching_away() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.game.player_selects(12);
    f.tick();
    CHECK(f.reg.active() == kNoWeapon);
    CHECK(f.backend.in_hand() == kNoWeapon);
    CHECK(!f.backend.fire_blocked(f.reg));
    // A level change afterwards does not force the custom weapon back.
    f.game.load_level(2);
    f.backend.level_loaded();
    f.tick(ProxyBackend::kRestoreDelayTicks + 2);
    CHECK(f.game.hand() == 12);
}

void test_save_keeps_the_proxy_out() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.backend.before_game_save(f.reg);
    CHECK(f.game.equip_slot(0) == 10);  // the save holds the wrench in hand, never 33
    CHECK(!f.game.owned(kProxy));
    CHECK(f.game.ammo(kProxy) == 0);
    CHECK(f.game.xp(kProxy) == 0);
    f.backend.after_game_save(f.reg);
    CHECK(f.game.equip_slot(0) == kProxy);
    CHECK(f.game.owned(kProxy));
    CHECK(f.game.ammo(kProxy) == 120);
}

void test_release_and_level_up() {
    Fixture f;
    CHECK(f.backend.block_level_up(f.reg, kProxy));
    CHECK(!f.backend.block_level_up(f.reg, 30));
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    // The real Lancer levels from its own kills only (after_record_death), so it is never blocked.
    CHECK(!f.backend.block_level_up(f.reg, 30));
    CHECK(!f.backend.block_level_up(f.reg, 42));
    CHECK(f.backend.request_hand(f.reg, kNoWeapon) == Result::Ok);
    CHECK(f.game.equip_log.back() == 10);
    CHECK(!f.game.owned(kProxy));
    CHECK(f.game.ammo(kProxy) == 0);
    CHECK(f.reg.active() == kNoWeapon);
    f.tick();
    CHECK(f.game.hand() == 10);
    CHECK(f.reg.state(f.a)->ammo == 120);  // the weapon's own state is kept
}

void test_refusals_and_timeout() {
    Fixture f;
    f.tick();
    WeaponDef bad = def_a();
    bad.id = "orw-test/bad";
    bad.presentation = 12;
    Registry reg2;
    Handle h;
    reg2.register_weapon("orw-test", bad, &h);
    reg2.grant(h);
    CHECK(f.backend.request_hand(reg2, h) == Result::InvalidField);
    f.reg.revoke(f.b);
    CHECK(f.backend.request_hand(f.reg, f.b) == Result::NotOwned);
    CHECK(f.backend.request_hand(f.reg, 99) == Result::Unknown);
    CHECK(f.game.equips == 0);

    // The game never carries out the equip: the switch gives up and unbinds.
    f.game.m_refuse_equip = true;
    f.backend.request_hand(f.reg, f.a);
    f.tick(ProxyBackend::kStepTimeoutTicks + 1);
    CHECK(!f.backend.switching());
    CHECK(f.reg.active() == kNoWeapon);
    CHECK(f.backend.bound() == kNoWeapon);
    CHECK(!f.game.owned(kProxy));
    CHECK(f.game.equips > 2);  // asked again while waiting
}

// A death the game records: Moby_RecordDeath's hook around the game raising `item`'s experience.
void kill(Fixture& f, int item, std::int32_t xp) {
    f.backend.before_record_death();
    f.game.set_xp(item, f.game.xp(item) + xp);
    f.backend.after_record_death(f.reg);
}

void test_lancer_look_kills_credit_the_custom_weapon() {
    Fixture f;
    f.game.set_xp(30, 1000);
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    CHECK(f.reg.active() == f.a);
    // The Lancer look has no shot moby: the game credits the item in hand, the proxy.
    kill(f, kProxy, 64);
    CHECK(f.reg.state(f.a)->xp == 64);
    CHECK(f.game.xp(kProxy) == 0);
    CHECK(f.game.xp(30) == 1000);
    CHECK(f.reg.state(f.b)->xp == 0);
    // Even if the look's own id were credited (no shot seen), it is A's while the proxy is in hand.
    kill(f, 30, 32);
    CHECK(f.reg.state(f.a)->xp == 96 && f.game.xp(30) == 1000);
    // The real Lancer in hand earns for itself.
    f.game.player_selects(30);
    f.tick();
    kill(f, 30, 200);
    CHECK(f.game.xp(30) == 1200 && f.reg.state(f.a)->xp == 96);
    // A death that gives nothing changes nothing.
    kill(f, 30, 0);
    CHECK(f.game.xp(30) == 1200);
}

// 0.5.4 diagnostics: a kill whose experience goes to an item nobody watches, or to none, is only
// logged: neither the custom weapon nor the game's value changes.
void test_unwatched_kill_is_only_logged() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.tick();
    CHECK(f.reg.active() == f.a);
    f.game.set_xp(5, 100);
    kill(f, 5, 40);
    CHECK(f.game.xp(5) == 140);
    CHECK(f.reg.state(f.a)->xp == 0);
    kill(f, kProxy, 0);
    CHECK(f.reg.state(f.a)->xp == 0);
    f.backend.before_record_death(0x123456u);
    f.backend.after_record_death(f.reg);
    CHECK(f.reg.state(f.a)->xp == 0);
}

// Phase 4c: a weapon that fires its own shots never lets the look's weapon fire, and its mod's
// shots take ammo through the registry only while it is in hand.
void test_custom_fire_weapon() {
    Fixture f(false);
    orw::WeaponDef d;
    d.id = "orw-test/custom";
    d.name = "Custom";
    d.presentation = ProxyBackend::look(30);
    d.max_ammo = 10;
    d.starting_ammo = 10;
    d.cooldown_seconds = 0.5f;
    d.flags = orw::kFlagCustomFire;
    orw::Handle c = orw::kNoWeapon;
    CHECK(f.reg.register_weapon("orw-test", d, &c) == orw::Result::Ok);
    f.reg.close();
    f.reg.grant(c);
    f.tick();
    CHECK(f.backend.custom_shot(f.reg, c) == orw::Result::NotAvailable);  // not in hand
    f.backend.request_hand(f.reg, c);
    f.tick();
    f.tick();
    CHECK(f.backend.in_hand(c));
    CHECK(f.backend.fire_blocked(f.reg));  // ammo and no cooldown, still blocked: custom fire
    CHECK(f.backend.custom_shot(f.reg, c) == orw::Result::Ok);
    CHECK(f.reg.state(c)->ammo == 9);
    CHECK(f.game.ammo(kProxy) == 9);
    CHECK(f.backend.custom_shot(f.reg, c) == orw::Result::Cooldown);
    float frame[16];
    CHECK(!f.backend.model_frame(c, frame));  // no model
    CHECK(!f.backend.in_hand(f.a));
}

void test_quick_select_slot() {
    Fixture f;
    f.backend.set_quick_select(true);
    f.game.m_quick = {24, 0, 22, 0, 0, 0, 0, 0};
    f.tick();
    f.backend.sync_quick_select(f.reg);
    CHECK(f.backend.quick_slot_of_proxy() == -1);  // nothing bound: never in a slot
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.tick();
    f.backend.sync_quick_select(f.reg);
    CHECK(f.game.m_quick[1] == kProxy);  // the first empty slot
    CHECK(f.game.m_quick[0] == 24 && f.game.m_quick[2] == 22);
    f.backend.sync_quick_select(f.reg);
    CHECK(f.game.m_quick[3] == 0);  // only once
    f.backend.before_game_save(f.reg);
    CHECK(f.game.m_quick[1] == 0);  // out of the save
    f.backend.after_game_save(f.reg);
    CHECK(f.game.m_quick[1] == kProxy);
    f.backend.set_quick_select(false);
    f.backend.sync_quick_select(f.reg);
    CHECK(f.backend.quick_slot_of_proxy() == -1);
}

void test_quick_select_per_slot() {
    Fixture f;
    f.backend.set_quick_select(true);
    f.game.m_quick = {24, 0, 22, 0, 0, 0, 0, 0};
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.tick();
    f.backend.sync_quick_select(f.reg);
    f.backend.request_hand(f.reg, f.b);
    for (int i = 0; i < 4; ++i) f.tick();
    f.backend.sync_quick_select(f.reg);
    CHECK(f.backend.quick_weapon(1) == f.a);
    CHECK(f.backend.quick_weapon(3) == f.b);
    CHECK(f.game.m_quick[3] == kProxy);
    // The player picks a stock weapon, then A's slot: A is bound before the game equips 33.
    f.game.m_hand = 24;
    f.tick();
    CHECK(f.reg.active() == orw::kNoWeapon);
    f.game.m_wheel = 1;
    f.backend.sync_quick_select(f.reg);
    CHECK(f.backend.bound() == f.a);
    f.game.m_hand = kProxy;
    f.tick();
    CHECK(f.reg.active() == f.a);
    // From A in hand to B's slot: the backend switches itself.
    f.game.m_wheel = 3;
    CHECK(!f.backend.on_game_equip(f.reg, kProxy));
    // Step 4: each slot of 33 shows its own weapon's look icon; stock slots are left alone.
    f.game.m_icon = {7, 0, 7, 0, 0, 0, 0, 0};
    f.backend.sync_quick_select(f.reg);
    CHECK(f.game.m_icon[1] >= 1000 && f.game.m_icon[3] >= 1000);
    CHECK(f.game.m_icon[1] != f.game.m_icon[3]);
    CHECK(f.game.m_icon[0] == 7 && f.game.m_icon[2] == 7);
    // Step 4b: a weapon's own installed icon wins, in its slot and in the bound row, until a load.
    f.backend.set_icon(f.reg, f.b, 61515);
    f.backend.sync_quick_select(f.reg);
    CHECK(f.game.m_icon[3] == 61515);
    CHECK(f.backend.icon_of(f.reg, f.b) == 61515);
    f.game.load_level(f.game.level());
    CHECK(f.backend.icon_of(f.reg, f.b) != 61515);
    // Step 2b: the ids go to the save data and come back into empty slots after a load.
    const auto ids = f.backend.quick_ids(f.reg);
    CHECK(ids[1] == f.reg.def(f.a)->id && ids[3] == f.reg.def(f.b)->id && ids[0].empty());
    {
        Fixture g;
        g.backend.set_quick_select(true);
        g.reg.grant(g.a);
        g.game.m_quick = {24, 0, 22, 0, 0, 0, 0, 0};
        g.backend.reset();
        g.backend.restore_quick(ids);
        g.tick();
        g.backend.sync_quick_select(g.reg);
        CHECK(g.game.m_quick[1] == kProxy && g.backend.quick_weapon(1) == g.a);
        CHECK(g.backend.bound() == g.a && g.game.owned(kProxy));  // so the wheel draws the slots
        CHECK(g.game.m_quick[3] == (g.reg.state(g.b)->owned ? kProxy : 0));
    }
    // A stock weapon's equip is left alone; the player clearing a slot forgets it.
    CHECK(f.backend.on_game_equip(f.reg, 22));
    f.game.m_quick[1] = 0;
    f.backend.sync_quick_select(f.reg);
    CHECK(f.backend.quick_weapon(1) == orw::kNoWeapon);
}

// 0.53.0 (B1): a wheel with more pages (EQS) swaps pages into the 8 slots and says which weapon
// each slot stands for; it puts page 1 back as the wheel closes, maybe before the framework's tick.
void test_quick_select_claimed_by_a_paged_wheel() {
    Fixture f;
    f.backend.set_quick_select(true);
    f.backend.set_quick_claimed(true);
    f.reg.grant(f.a);
    f.reg.grant(f.b);
    f.game.m_quick = {24, 0, 22, 0, 0, 0, 0, 0};
    f.game.m_stamp = 5;
    f.tick();
    f.backend.sync_quick_select(f.reg);
    CHECK(f.backend.bound() == kNoWeapon);
    // Page 2 shown: B in slot 0. Nothing was bound, so B is bound for the wheel to draw it.
    f.game.m_quick = {kProxy, 0, 0, 0, 0, 0, 0, 0};
    CHECK(f.backend.set_slot_weapon(f.reg, 0, f.b) == orw::Result::Ok);
    for (int i = 1; i < 8; ++i) CHECK(f.backend.set_slot_weapon(f.reg, i, kNoWeapon) == orw::Result::Ok);
    CHECK(f.backend.bound() == f.b && f.game.owned(kProxy));
    f.backend.sync_quick_select(f.reg);
    CHECK(f.backend.quick_weapon(0) == f.b && f.game.m_quick[0] == kProxy);  // kept, not forgotten
    // The wheel closes on slot 0 of page 2: the wheel mod puts page 1 back before the tick.
    f.game.m_wheel = 0;
    f.game.m_stamp = 6;
    f.game.m_quick = {24, 0, 22, 0, 0, 0, 0, 0};
    CHECK(f.backend.set_slot_weapon(f.reg, 0, kNoWeapon) == orw::Result::Ok);
    f.backend.sync_quick_select(f.reg);
    CHECK(f.backend.bound() == f.b);  // B, from the slot as it was while the wheel was open
    f.game.m_hand = kProxy;
    f.tick();
    CHECK(f.reg.active() == f.b);
    // Claimed: B was given no slot on page 1 by the framework.
    f.backend.sync_quick_select(f.reg);
    CHECK(f.backend.quick_slot_of_proxy() == -1);
    // Page 2 again, A in slot 0 this time; the wheel closes on slot 0 again (same number): A.
    f.game.m_quick = {kProxy, 0, 0, 0, 0, 0, 0, 0};
    f.backend.set_slot_weapon(f.reg, 0, f.a);
    f.backend.sync_quick_select(f.reg);
    f.game.m_stamp = 7;
    f.game.m_quick = {24, 0, 22, 0, 0, 0, 0, 0};
    f.backend.set_slot_weapon(f.reg, 0, kNoWeapon);
    f.backend.sync_quick_select(f.reg);
    CHECK(f.backend.switching());  // A in hand through the wrench
    for (int i = 0; i < 6; ++i) f.tick();
    CHECK(f.reg.active() == f.a);
    // A handle that is no weapon, or a slot out of range, is refused.
    CHECK(f.backend.set_slot_weapon(f.reg, 0, 99) == orw::Result::Unknown);
    CHECK(f.backend.set_slot_weapon(f.reg, 8, f.a) == orw::Result::Unknown);
}

void test_thrown_bomb_credits_its_weapon_after_a_switch() {
    Fixture f;
    f.game.set_xp(42, 500);
    f.tick();
    f.backend.request_hand(f.reg, f.b);
    f.tick();
    CHECK(f.reg.active() == f.b);
    f.backend.shot_fired(f.reg, 42, 5, true);
    CHECK(f.backend.shots_in_flight() == 1);
    kill(f, 42, 100);  // the bomb lands while B is still in hand
    CHECK(f.reg.state(f.b)->xp == 100 && f.game.xp(42) == 500);
    f.backend.shot_ended(f.reg, 5, 42, 1);
    CHECK(f.backend.shots_in_flight() == 0);

    // Throw, then switch to the wrench before it lands: still B's. The game reports the shot as
    // the proxy (PAL run 1) and credits the kill to 42.
    f.backend.shot_fired(f.reg, kProxy, 6, true);
    f.game.player_selects(10);
    f.tick(3);
    CHECK(f.reg.active() == kNoWeapon);
    kill(f, 42, 50);
    CHECK(f.reg.state(f.b)->xp == 150 && f.game.xp(42) == 500);
    // Its blast kills just after it ended: still B's, within the grace.
    f.backend.shot_ended(f.reg, 6, kProxy, 1);
    f.tick(10);
    kill(f, 42, 50);
    CHECK(f.reg.state(f.b)->xp == 200 && f.game.xp(42) == 500);
    // An enemy whose death animation ends 3 seconds later (NTSC-U run 1): still B's.
    f.tick(180);
    kill(f, 42, 10);
    CHECK(f.reg.state(f.b)->xp == 210 && f.game.xp(42) == 500);
    // Long after: a kill on 42 with no shot of B's about is the real bomb's.
    f.tick(300);  // past the grace (kShotGraceTicks)
    kill(f, 42, 70);
    CHECK(f.reg.state(f.b)->xp == 210 && f.game.xp(42) == 570);
}

// 0.58.0: a custom fire weapon's mod posts its hits through the service (note_hit). The game
// credits each hit to the item in hand (33); the kill is the weapon that hit, even after a switch.
void test_custom_hit_credits_its_weapon_after_a_switch() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.tick();
    CHECK(f.reg.active() == f.a);
    f.backend.note_hit(f.a, 7);  // A hits the enemy in slot 7
    f.backend.request_hand(f.reg, f.b);
    f.tick(3);
    CHECK(f.reg.active() == f.b);
    // It dies 2 seconds later while B is in hand: A's.
    f.tick(120);
    f.backend.before_record_death(0x1000u, 7);
    f.game.set_xp(kProxy, f.game.xp(kProxy) + 40);
    f.backend.after_record_death(f.reg);
    CHECK(f.reg.state(f.a)->xp == 40);
    CHECK(f.reg.state(f.b)->xp == 0);
    CHECK(f.game.xp(kProxy) == 0);
    // Another enemy no custom hit touched: the old rule (nothing fired: the one in hand).
    f.backend.before_record_death(0x2000u, 8);
    f.game.set_xp(kProxy, f.game.xp(kProxy) + 10);
    f.backend.after_record_death(f.reg);
    CHECK(f.reg.state(f.b)->xp == 10 && f.reg.state(f.a)->xp == 40);
    // A note is used once, and expires.
    f.backend.note_hit(f.a, 9);
    f.tick(700);
    f.backend.before_record_death(0x3000u, 9);
    f.game.set_xp(kProxy, f.game.xp(kProxy) + 5);
    f.backend.after_record_death(f.reg);
    CHECK(f.reg.state(f.a)->xp == 40 && f.reg.state(f.b)->xp == 15);
}

// 0.58.0: with no shot or hit to follow, a kill on the proxy goes to the custom weapon that fired
// last (within the grace), not to the one in hand.
void test_unfollowed_kill_goes_to_the_last_weapon_that_fired() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.tick();
    f.backend.note_fired(f.a);
    f.backend.request_hand(f.reg, f.b);
    f.tick(3);
    CHECK(f.reg.active() == f.b);
    kill(f, kProxy, 30);
    CHECK(f.reg.state(f.a)->xp == 30 && f.reg.state(f.b)->xp == 0);
    // Past the grace: the one in hand again.
    f.tick(400);
    kill(f, kProxy, 20);
    CHECK(f.reg.state(f.a)->xp == 30 && f.reg.state(f.b)->xp == 20);
}

void test_real_and_custom_bombs_together() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.b);
    f.tick();
    f.backend.shot_fired(f.reg, 42, 7, true);   // B's
    f.game.player_selects(42);
    f.tick();
    f.backend.shot_fired(f.reg, 42, 8, true);   // the real Gravity Bomb's
    CHECK(f.backend.shots_in_flight() == 2);
    kill(f, 42, 40);  // the oldest in flight lands first: B's
    CHECK(f.reg.state(f.b)->xp == 40 && f.game.xp(42) == 0);
    f.backend.shot_ended(f.reg, 7, 42, 1);
    kill(f, 42, 40);  // the one still flying: the real bomb's
    CHECK(f.reg.state(f.b)->xp == 40 && f.game.xp(42) == 40);
    // Shots of other weapons and shots with no moby are not followed.
    f.backend.shot_fired(f.reg, 12, 9, true);
    f.backend.shot_fired(f.reg, 30, 0, false);
    CHECK(f.backend.shots_in_flight() == 1);
    // A level change drops them all.
    f.game.load_level(3);
    f.tick();
    CHECK(f.backend.shots_in_flight() == 0);
}

void test_proxy_xp_with_nothing_bound_is_dropped() {
    Fixture f;
    f.tick();
    kill(f, kProxy, 64);
    CHECK(f.game.xp(kProxy) == 0);
    CHECK(f.reg.state(f.a)->xp == 0 && f.reg.state(f.b)->xp == 0);
}

void test_xp_scale() {
    FakeGame game;
    Registry reg;
    WeaponDef d = def_a();
    d.xp_scale = 0.5f;
    Handle h;
    reg.register_weapon("orw-test", d, &h);
    reg.close();
    reg.grant(h);
    ProxyBackend backend(game, true, "test");
    backend.tick(reg);
    backend.request_hand(reg, h);
    game.step();
    backend.tick(reg);
    backend.before_record_death();
    game.set_xp(kProxy, 65);
    backend.after_record_death(reg);
    CHECK(reg.state(h)->xp == 33);  // 32.5 rounds to 33
}

void test_level_up_changes_look_and_cap() {
    FakeGame game;
    Registry reg;
    WeaponDef d = def_b();
    d.level_xp = {100};
    d.level_max_ammo = {12, 20};
    d.level_presentation = {0, ProxyBackend::look(42, 5)};  // past the chain's end: its last row
    CHECK(ProxyBackend::valid_presentations(d));
    Handle h;
    reg.register_weapon("orw-test", d, &h);
    reg.close();
    reg.grant(h);
    ProxyBackend backend(game, true, "test");
    auto tick = [&](int n) {
        for (int i = 0; i < n; ++i) {
            game.step();
            reg.tick(1.0f / 60.0f);
            backend.tick(reg);
        }
    };
    tick(1);
    backend.request_hand(reg, h);
    tick(1);
    CHECK(reg.active() == h && game.u32(kProxy, rec::kClass) == 3299);
    CHECK(game.u16(kProxy, rec::kAmmoMax) == 12);
    backend.shot_fired(reg, 42, 11, true);
    backend.before_record_death();
    game.set_xp(42, 100);
    backend.after_record_death(reg);
    CHECK(reg.state(h)->level == 2 && reg.state(h)->ammo == 20);
    CHECK(game.xp(42) == 0);
    // The next tick shows the new look: wrench first, then the proxy made from row 72.
    tick(1);
    CHECK(backend.switching());
    tick(3);
    CHECK(!backend.switching() && game.hand() == kProxy && reg.active() == h);
    CHECK(game.u32(kProxy, rec::kClass) == 4100);
    CHECK(game.u16(kProxy, rec::kAmmoMax) == 20);
    CHECK(game.ammo(kProxy) == 20);
    // And stays put (no switch every tick).
    const int equips = game.equips;
    tick(30);
    CHECK(game.equips == equips);

    WeaponDef bad = def_b();
    bad.level_xp = {100};
    bad.level_presentation = {0, 12};
    CHECK(!ProxyBackend::valid_presentations(bad));
    bad.level_presentation = {0, ProxyBackend::look(42, 9)};
    CHECK(!ProxyBackend::valid_presentations(bad));
}

void test_reset() {
    Fixture f;
    f.tick();
    f.backend.request_hand(f.reg, f.a);
    f.tick();
    f.backend.reset();
    CHECK(f.backend.bound() == kNoWeapon);
    CHECK(!f.backend.switching());
}

void test_model_in_the_hand() {
    FakeGame game;
    Registry reg;
    WeaponDef d = def_a();
    d.id = "orw-test/c";
    d.model = "rac1/mobys/moby_168.glb";
    d.model_scale = 0.15f;
    Handle c, a;
    reg.register_weapon("orw-test", d, &c);
    reg.register_weapon("orw-test", def_a(), &a);
    reg.close();
    reg.grant(c);
    reg.grant(a);
    ProxyBackend backend(game, true, "test");
    auto tick = [&](int n) {
        for (int i = 0; i < n; ++i) {
            game.step();
            reg.tick(1.0f / 60.0f);
            backend.tick(reg);
        }
    };
    tick(1);
    CHECK(game.prop_creates == 0);  // nothing until a weapon with a model is in hand
    backend.request_hand(reg, c);
    tick(2);
    CHECK(reg.active() == c);
    CHECK(backend.showing_model());
    CHECK(game.prop_creates == 1 && game.m_prop_visible && game.m_held_hidden);
    CHECK(game.m_last_scale > 0.149f && game.m_last_scale < 0.151f);
    // Stays put: no attach every tick.
    const int attaches = game.prop_attaches;
    tick(30);
    CHECK(game.prop_attaches == attaches && game.prop_creates == 1);
    // A tuning change re-attaches with the new placement.
    const float off[3] = {0.0f, 0.1f, 0.0f}, rot[3] = {0.0f, 0.0f, 90.0f};
    CHECK(reg.set_model_placement(c, 0.2f, off, rot) == Result::Ok);
    CHECK(reg.set_model_placement(c, -1.0f, off, rot) == Result::InvalidField);
    tick(1);
    CHECK(game.prop_attaches == attaches + 1);
    float m[16];
    ProxyBackend::model_matrix(*reg.def(c), m);
    CHECK(m[13] > 0.099f && m[13] < 0.101f && m[15] == 1.0f);
    CHECK(m[1] > 0.199f && m[1] < 0.201f);  // 90 degrees about z: x axis to y, scaled
    // Switching to a weapon without a model: the game's own look comes back.
    backend.request_hand(reg, a);
    tick(1);
    CHECK(!backend.showing_model() && !game.m_prop_visible && !game.m_held_hidden);
    tick(4);
    CHECK(reg.active() == a && !backend.showing_model());
    // Back to C: the same prop, attached to the new held moby.
    backend.request_hand(reg, c);
    tick(5);
    CHECK(reg.active() == c && backend.showing_model() && game.prop_creates == 1);
    // The player picks a stock weapon: the model goes.
    game.player_selects(12);
    tick(1);
    CHECK(!backend.showing_model() && !game.m_held_hidden);
    // A level change: the prop went with the level, a new one is made.
    backend.request_hand(reg, c);
    tick(3);
    CHECK(backend.showing_model());
    game.load_level(4);
    backend.level_loaded();
    tick(ProxyBackend::kRestoreDelayTicks + 5);
    CHECK(reg.active() == c && backend.showing_model() && game.prop_creates == 2);
    // A refused model: asked once a load, the stock look stays, nothing else breaks.
    game.m_refuse_prop = true;
    game.load_level(5);
    backend.level_loaded();
    tick(ProxyBackend::kRestoreDelayTicks + 30);
    CHECK(reg.active() == c && !backend.showing_model() && game.prop_creates == 3);
    CHECK(!game.m_held_hidden);

    // A refused attach (NTSC-U, 0.5.0): tried again once a second, not every tick; the stock
    // look stays; once taken, the model shows.
    game.m_refuse_prop = false;
    game.m_refuse_attach = true;
    game.load_level(6);
    backend.level_loaded();
    tick(ProxyBackend::kRestoreDelayTicks + 5);
    const int before = game.prop_attaches;
    tick(120);
    CHECK(game.prop_attaches - before <= 3);
    CHECK(!backend.showing_model() && !game.m_held_hidden && reg.active() == c);
    game.m_refuse_attach = false;
    tick(61);
    CHECK(backend.showing_model() && game.m_held_hidden);
}

void test_model_for_each_level() {
    FakeGame game;
    Registry reg;
    WeaponDef d = def_a();
    d.id = "orw-test/c";
    d.level_xp = {100, 200};
    d.level_max_ammo.clear();
    d.model = "one.glb";
    d.model_scale = 0.5f;
    d.level_model = {"", "two.glb", ""};
    d.level_model_scale = {1.0f, 2.0f, 1.0f};
    Handle c, a;
    CHECK(reg.register_weapon("orw-test", d, &c) == Result::Ok);
    WeaponDef other = def_a();
    other.model = "other.glb";
    CHECK(reg.register_weapon("orw-test", other, &a) == Result::Ok);
    reg.close();
    reg.grant(c);
    reg.grant(a);
    ProxyBackend backend(game, true, "test");
    auto tick = [&](int n) {
        for (int i = 0; i < n; ++i) {
            game.step();
            reg.tick(1.0f / 60.0f);
            backend.tick(reg);
        }
    };
    tick(1);
    backend.request_hand(reg, c);
    tick(3);
    CHECK(backend.showing_model() && game.m_last_model == "one.glb" && game.m_last_scale == 0.5f);
    // A level-up changes the model in the hand at once.
    reg.add_xp(c, 100);
    tick(2);
    CHECK(reg.state(c)->level == 2);
    CHECK(backend.showing_model() && game.m_last_model == "two.glb" && game.m_last_scale == 1.0f);
    CHECK(game.m_held_hidden && game.prop_creates == 2);
    // The last level has none of its own: the weapon's, made already.
    reg.add_xp(c, 100);
    tick(2);
    CHECK(reg.state(c)->level == 3 && backend.showing_model() && game.m_last_scale == 0.5f);
    CHECK(game.prop_creates == 2);
    // Changing between weapons makes no more props than there are models.
    for (int i = 0; i < 6; ++i) {
        backend.request_hand(reg, i % 2 == 0 ? a : c);
        tick(6);
        CHECK(backend.showing_model());
    }
    CHECK(game.prop_creates == 3);
}

}  // namespace

int main() {
    test_disabled_backend_does_nothing();
    test_bind_from_wrench();
    test_switch_goes_through_the_wrench();
    test_ammo_and_cooldown_are_per_weapon();
    test_other_ammo_untouched();
    test_level_start_puts_the_weapon_back();
    test_menu_page_with_an_unbound_proxy_in_hand();
    test_flight_through_the_ship_level();
    test_game_puts_the_proxy_back();
    test_adopting_an_empty_weapon_logs_once();
    test_row_repaired_if_reloaded();
    test_player_switching_away();
    test_save_keeps_the_proxy_out();
    test_game_ammo_pickup_credits_the_bound_weapon();
    test_release_and_level_up();
    test_lancer_look_kills_credit_the_custom_weapon();
    test_unwatched_kill_is_only_logged();
    test_custom_fire_weapon();
    test_quick_select_slot();
    test_quick_select_per_slot();
    test_quick_select_claimed_by_a_paged_wheel();
    test_thrown_bomb_credits_its_weapon_after_a_switch();
    test_custom_hit_credits_its_weapon_after_a_switch();
    test_unfollowed_kill_goes_to_the_last_weapon_that_fired();
    test_real_and_custom_bombs_together();
    test_proxy_xp_with_nothing_bound_is_dropped();
    test_xp_scale();
    test_level_up_changes_look_and_cap();
    test_model_in_the_hand();
    test_model_for_each_level();
    test_refusals_and_timeout();
    test_reset();
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
