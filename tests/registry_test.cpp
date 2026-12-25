// Host unit tests for the engine-free registry (src/core). No SDK, no game.
#include "core/page_groups.hpp"
#include "core/registry.hpp"

#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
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
#define CHECK_EQ_R(a, b) CHECK((a) == (b))

using namespace orw;

WeaponDef pulse() {
    WeaponDef d;
    d.id = "orw-test/pulse";
    d.name = "Test Pulse";
    d.description = "Fast, small shots.";
    d.presentation = 30;
    d.max_ammo = 120;
    d.starting_ammo = 60;
    d.ammo_per_shot = 1;
    d.cooldown_seconds = 0.15f;
    return d;
}

WeaponDef lobber() {
    WeaponDef d;
    d.id = "orw-test/lobber";
    d.name = "Test Lobber";
    d.presentation = 42;
    d.max_ammo = 12;
    d.starting_ammo = 6;
    d.ammo_per_shot = 2;
    d.cooldown_seconds = 1.0f;
    return d;
}

void test_validation() {
    CHECK(Registry::valid_mod_id("orw-test"));
    CHECK(!Registry::valid_mod_id(""));
    CHECK(!Registry::valid_mod_id("Bad"));

    WeaponDef d = pulse();
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::Ok);
    CHECK_EQ_R(Registry::validate("other-mod", d), Result::InvalidId);  // prefix must be the caller

    for (const char* bad : {"orw-test", "orw-test/", "orw-test//x", "orw-test/Upper", "orw-test/a b",
                            "/x", "orw-test/x/"}) {
        d = pulse();
        d.id = bad;
        CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidId);
    }
    d = pulse();
    d.id = "orw-test/" + std::string(60, 'a');  // 69 chars
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidId);
    d = pulse();
    d.id = "orw-test/sub/name";
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::Ok);

    d = pulse(); d.name = "";                       CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d = pulse(); d.name = std::string(41, 'x');     CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d = pulse(); d.name = "tab\there";              CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d = pulse(); d.starting_ammo = 121;             CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d = pulse(); d.max_ammo = -1;                   CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d = pulse(); d.cooldown_seconds = NAN;          CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d = pulse(); d.cooldown_seconds = -0.1f;        CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d = pulse(); d.cooldown_seconds = 61.0f;        CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d = pulse(); d.flags = 0x80;                    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
}

void test_registration_and_lookup() {
    Registry r;
    Handle a = kNoWeapon, b = kNoWeapon;
    CHECK_EQ_R(r.register_weapon("orw-test", pulse(), &a), Result::Ok);
    CHECK_EQ_R(r.register_weapon("orw-test", lobber(), &b), Result::Ok);
    CHECK(a == 1 && b == 2);
    CHECK_EQ_R(r.register_weapon("orw-test", pulse()), Result::Taken);
    CHECK(r.size() == 2);
    CHECK(r.find("orw-test/pulse") == a);
    CHECK(r.find("orw-test/lobber") == b);
    CHECK(r.find("orw-test/none") == kNoWeapon);
    CHECK(r.def(a)->name == "Test Pulse");
    CHECK(r.def(0) == nullptr && r.def(3) == nullptr && r.state(99) == nullptr);
    CHECK(r.owner_mod(a) == "orw-test");
    // Sorted by string id: lobber < pulse.
    CHECK(r.sorted().size() == 2 && r.sorted()[0] == b && r.sorted()[1] == a);

    r.close();
    CHECK(r.closed());
    WeaponDef late = pulse();
    late.id = "orw-test/late";
    CHECK_EQ_R(r.register_weapon("orw-test", late), Result::Closed);
    CHECK(r.size() == 2);
}

void test_layout_hash_is_order_independent() {
    Registry r1, r2;
    r1.register_weapon("orw-test", pulse());
    r1.register_weapon("orw-test", lobber());
    r2.register_weapon("orw-test", lobber());
    r2.register_weapon("orw-test", pulse());
    CHECK(r1.layout_hash() == r2.layout_hash());
    Registry r3;
    WeaponDef p = pulse();
    p.max_ammo = 100;
    r3.register_weapon("orw-test", p);
    r3.register_weapon("orw-test", lobber());
    CHECK(r1.layout_hash() != r3.layout_hash());
}

void test_independent_state() {
    Registry r;
    Handle a, b;
    r.register_weapon("orw-test", pulse(), &a);
    r.register_weapon("orw-test", lobber(), &b);
    r.close();

    CHECK(!r.state(a)->owned);
    CHECK_EQ_R(r.fire(a), Result::NotOwned);
    CHECK_EQ_R(r.set_active(a), Result::NotOwned);

    CHECK_EQ_R(r.grant(a), Result::Ok);
    CHECK_EQ_R(r.grant(b), Result::Ok);
    CHECK(r.state(a)->ammo == 60 && r.state(b)->ammo == 6);

    // Firing A spends A's ammo and starts A's cooldown only.
    CHECK_EQ_R(r.fire(a), Result::Ok);
    CHECK(r.state(a)->ammo == 59);
    CHECK(r.state(b)->ammo == 6);
    CHECK(r.state(a)->cooldown_remaining > 0.0f);
    CHECK(r.state(b)->cooldown_remaining == 0.0f);
    CHECK_EQ_R(r.fire(a), Result::Cooldown);
    CHECK_EQ_R(r.fire(b), Result::Ok);
    CHECK(r.state(b)->ammo == 4);  // ammo_per_shot 2

    // Cooldowns run independently, in hand or not.
    r.tick(0.2f);
    CHECK(r.state(a)->cooldown_remaining == 0.0f);
    CHECK(r.state(b)->cooldown_remaining > 0.7f);
    CHECK_EQ_R(r.fire(a), Result::Ok);
    CHECK_EQ_R(r.fire(b), Result::Cooldown);
    r.tick(1.0f);
    CHECK_EQ_R(r.fire(b), Result::Ok);
    CHECK_EQ_R(r.fire(b), Result::Cooldown);
    r.tick(1.0f);
    CHECK_EQ_R(r.fire(b), Result::Ok);  // 0 left
    r.tick(1.0f);
    CHECK_EQ_R(r.fire(b), Result::NoAmmo);
    CHECK(r.state(b)->ammo == 0);
    CHECK(r.state(a)->ammo == 58);

    // Ammo arithmetic.
    std::int32_t left = 0;
    CHECK_EQ_R(r.add_ammo(b, 20, &left), Result::Ok);
    CHECK(r.state(b)->ammo == 12 && left == 8);
    CHECK_EQ_R(r.add_ammo(b, -15, &left), Result::Ok);
    CHECK(r.state(b)->ammo == 0 && left == -3);
    CHECK_EQ_R(r.set_ammo(a, 500), Result::Ok);
    CHECK(r.state(a)->ammo == 120);
    CHECK_EQ_R(r.set_ammo(99, 1), Result::Unknown);

    // Granting again keeps the ammo.
    r.set_ammo(a, 7);
    r.grant(a);
    CHECK(r.state(a)->ammo == 7);
}

void test_active_weapon() {
    Registry r;
    Handle a, b;
    r.register_weapon("orw-test", pulse(), &a);
    r.register_weapon("orw-test", lobber(), &b);
    r.close();
    r.grant(a);
    r.grant(b);

    CHECK(r.active() == kNoWeapon);
    CHECK_EQ_R(r.set_active(a), Result::Ok);
    CHECK(r.active() == a);
    CHECK_EQ_R(r.set_active(b), Result::Ok);
    CHECK(r.active() == b);
    CHECK_EQ_R(r.set_active(kNoWeapon), Result::Ok);
    CHECK(r.active() == kNoWeapon);

    // Unavailable and empty weapons are refused; dry fire allows empty.
    r.set_available(a, false);
    CHECK_EQ_R(r.set_active(a), Result::NotAvailable);
    r.set_available(a, true);
    r.set_ammo(b, 1);  // below ammo_per_shot 2
    CHECK_EQ_R(r.set_active(b), Result::NoAmmo);

    // Revoking the active weapon clears it.
    r.set_active(a);
    r.revoke(a);
    CHECK(r.active() == kNoWeapon);
    CHECK(!r.state(a)->owned);
    CHECK_EQ_R(r.set_active(99), Result::Unknown);
}

void test_endless_and_dry_fire() {
    Registry r;
    WeaponDef d;
    d.id = "orw-test/endless";
    d.name = "Endless";
    d.max_ammo = 0;
    d.ammo_per_shot = 1;
    d.flags = kFlagStartsOwned;
    Handle h;
    CHECK_EQ_R(r.register_weapon("orw-test", d, &h), Result::Ok);
    CHECK(r.state(h)->owned);
    for (int i = 0; i < 100; ++i) CHECK_EQ_R(r.fire(h), Result::Ok);
    CHECK(r.state(h)->shots == 100);

    WeaponDef e = lobber();
    e.id = "orw-test/dry";
    e.starting_ammo = 0;
    e.flags = kFlagDryFire;
    Handle dry;
    r.register_weapon("orw-test", e, &dry);
    r.grant(dry);
    CHECK_EQ_R(r.set_active(dry), Result::Ok);
    CHECK_EQ_R(r.fire(dry), Result::NoAmmo);
}

void test_observers_and_revision() {
    Registry r;
    std::vector<std::pair<Event, Handle>> seen;
    const int id = r.observe([&seen](Event e, Handle h) { seen.emplace_back(e, h); });
    Handle a;
    r.register_weapon("orw-test", pulse(), &a);
    r.close();
    const auto rev = r.revision();
    r.grant(a);
    r.set_active(a);
    r.fire(a);
    CHECK(r.revision() > rev);
    CHECK(seen.size() == 5);
    CHECK(seen[0].first == Event::Registered && seen[0].second == a);
    CHECK(seen[1].first == Event::Closed);
    CHECK(seen[2].first == Event::Owned);
    CHECK(seen[3].first == Event::Activated && seen[3].second == a);
    CHECK(seen[4].first == Event::Fired);
    r.unobserve(id);
    r.fire(a);  // cooldown: refused, no event anyway
    r.tick(1.0f);
    r.fire(a);
    CHECK(seen.size() == 5);
}

void test_save_and_load() {
    Registry r;
    Handle a, b;
    r.register_weapon("orw-test", pulse(), &a);
    r.register_weapon("orw-test", lobber(), &b);
    r.close();
    r.grant(a);
    r.set_ammo(a, 33);
    r.grant(b);
    r.set_ammo(b, 5);
    r.set_available(b, false);
    r.set_active(a);
    const std::vector<std::uint8_t> saved = r.save();

    // Load into a session with only the pulse registered: the lobber's record stays dormant.
    Registry only_a;
    Handle a2;
    only_a.register_weapon("orw-test", pulse(), &a2);
    only_a.close();
    CHECK_EQ_R(only_a.load(saved), Result::Ok);
    CHECK(only_a.state(a2)->owned && only_a.state(a2)->ammo == 33);
    CHECK(only_a.active() == a2);
    const std::vector<std::uint8_t> resaved = only_a.save();

    // Reinstalled: the dormant record comes back.
    Registry both;
    Handle a3, b3;
    both.register_weapon("orw-test", pulse(), &a3);
    both.register_weapon("orw-test", lobber(), &b3);
    both.close();
    CHECK_EQ_R(both.load(resaved), Result::Ok);
    CHECK(both.state(b3)->owned && both.state(b3)->ammo == 5 && !both.state(b3)->available);
    CHECK(both.state(a3)->ammo == 33);

    // Corrupt data changes nothing.
    std::vector<std::uint8_t> bad = saved;
    bad.resize(bad.size() - 3);
    CHECK_EQ_R(both.load(bad), Result::BadData);
    CHECK(both.state(a3)->ammo == 33);
    CHECK_EQ_R(both.load({}), Result::BadData);
    CHECK_EQ_R(both.load({'X', 'Y', 'Z', 'W', 1, 0, 0, 0}), Result::BadData);

    // A new game.
    both.reset();
    CHECK(!both.state(a3)->owned && both.active() == kNoWeapon);
}

WeaponDef levelled() {
    WeaponDef d = lobber();
    d.id = "orw-test/levelled";
    d.max_ammo = 12;
    d.starting_ammo = 6;
    d.level_xp = {100, 300};
    d.level_max_ammo = {12, 16, 20};
    d.level_presentation = {0, 0, 43};
    d.ammo_price = 50;
    return d;
}

void test_experience_validation() {
    WeaponDef d = levelled();
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::Ok);
    d.level_xp = {100, 100};
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);  // must rise
    d = levelled();
    d.level_xp = {0, 300};
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d = levelled();
    d.level_max_ammo = {12, 16};
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);  // one per level
    d = levelled();
    d.level_max_ammo = {12, 16, 0};
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d = levelled();
    d.level_max_ammo = {4, 16, 20};
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);  // starting ammo above level 1's
    d = levelled();
    d.level_xp = {1, 2, 3, 4, 5, 6, 7, 8};
    d.level_max_ammo.clear();
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);  // 9 levels
    d = levelled();
    d.level_presentation = {1, 2, 3, 4};
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d = levelled();
    d.xp_scale = -1.0f;
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d.xp_scale = NAN;
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d = levelled();
    d.max_ammo = 0;
    d.starting_ammo = 0;
    d.level_max_ammo.clear();
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);  // endless can't be bought
    d.ammo_price = 0;
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::Ok);
}

void test_experience() {
    Registry r;
    Handle a, l;
    r.register_weapon("orw-test", pulse(), &a);
    r.register_weapon("orw-test", levelled(), &l);
    r.close();

    CHECK_EQ_R(r.add_xp(l, 10), Result::NotOwned);
    r.grant(a);
    r.grant(l);
    CHECK(r.state(l)->level == 1 && r.max_ammo(l) == 12 && r.presentation(l) == 42);

    std::uint32_t into = 0, span = 0;
    r.level_progress(l, &into, &span);
    CHECK(into == 0 && span == 100);

    int ups = 0, xps = 0;
    r.observe([&](Event e, Handle) {
        if (e == Event::LevelUp) ++ups;
        if (e == Event::Experience) ++xps;
    });

    std::uint32_t gained = 9;
    CHECK_EQ_R(r.add_xp(l, 60, &gained), Result::Ok);
    CHECK(gained == 0 && r.state(l)->xp == 60 && r.state(l)->level == 1 && r.state(l)->ammo == 6);
    r.level_progress(l, &into, &span);
    CHECK(into == 60 && span == 100);

    CHECK_EQ_R(r.add_xp(l, 50, &gained), Result::Ok);  // 110: level 2, filled to 16
    CHECK(gained == 1 && r.state(l)->level == 2 && r.max_ammo(l) == 16 && r.state(l)->ammo == 16);
    r.level_progress(l, &into, &span);
    CHECK(into == 10 && span == 200);
    CHECK(ups == 1 && xps == 2);

    // XP of one weapon is its own.
    CHECK(r.state(a)->xp == 0 && r.state(a)->level == 1);

    // Two levels at once, last level, no more progress, look changes.
    CHECK_EQ_R(r.add_xp(a, 1000), Result::Ok);
    CHECK(r.state(a)->level == 1);  // pulse has no levels
    r.set_ammo(l, 3);
    CHECK_EQ_R(r.add_xp(l, 10000, &gained), Result::Ok);
    CHECK(gained == 1 && r.state(l)->level == 3 && r.state(l)->ammo == 20 && r.presentation(l) == 43);
    r.level_progress(l, &into, &span);
    CHECK(into == 0 && span == 0);
    CHECK_EQ_R(r.add_xp(l, 0xFFFFFFFFu), Result::Ok);
    CHECK(r.state(l)->xp == 0xFFFFFFFFu);  // saturates

    Registry r2;
    Handle l2;
    r2.register_weapon("orw-test", levelled(), &l2);
    r2.close();
    r2.grant(l2);
    std::uint32_t g2 = 0;
    r2.add_xp(l2, 400, &g2);
    CHECK(g2 == 2 && r2.state(l2)->level == 3);
}

void test_model_validation() {
    WeaponDef d = pulse();
    d.model = "rac1/mobys/moby_168.glb";
    d.model_scale = 0.15f;
    d.model_offset[1] = -0.2f;
    d.model_rotation[2] = 90.0f;
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::Ok);
    for (const char* bad : {"model.obj", "/abs/model.glb", "../model.glb", "a\\b.glb", ".glb"}) {
        d.model = bad;
        CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    }
    d.model = "m.glb";
    // A model for each level, no more than the levels there are.
    d.level_model = {"", "m2.glb"};
    d.level_model_scale = {1.0f, 2.0f};
    CHECK(Registry().register_weapon("orw-test", d, nullptr) == (d.level_xp.empty() ? Result::InvalidField : Result::Ok));
    d.level_xp = {10};
    d.level_max_ammo.clear();
    CHECK(Registry().register_weapon("orw-test", d, nullptr) == Result::Ok);
    CHECK(d.model_at(1) == "m.glb" && d.model_at(2) == "m2.glb" && d.model_at(3) == "m.glb");
    CHECK(d.model_scale_at(2) == 2.0f * d.model_scale_at(1));
    d.level_model[1] = "../m2.glb";
    CHECK(Registry().register_weapon("orw-test", d, nullptr) == Result::InvalidField);
    d.level_model[1] = "m2.glb";
    d.level_model_scale[1] = 0.0f;
    CHECK(Registry().register_weapon("orw-test", d, nullptr) == Result::InvalidField);
    d.level_model.clear();
    d.level_model_scale.clear();
    // A name for each level.
    d.level_name = {"", "Second"};
    {
        Registry r;
        Handle h = orw::kNoWeapon;
        CHECK(r.register_weapon("orw-test", d, &h) == Result::Ok);
        CHECK(r.name(h) == d.name && r.name(h + 1).empty());
        CHECK(r.grant(h) == Result::Ok && r.add_xp(h, 10) == Result::Ok);
        CHECK(r.name(h) == "Second" && r.def(h)->name == d.name);
        CHECK(r.name_with_level(h) == "Second");  // a level's own name needs no number
        CHECK(r.level_count(h) == 2 && r.level_count(h + 1) == 0);
    }
    for (const std::string& bad : {std::string(41, 'x'), std::string("two\nlines")}) {
        d.level_name[1] = bad;
        CHECK(Registry().register_weapon("orw-test", d, nullptr) == Result::InvalidField);
    }
    d.level_name = {"", "", "Third"};
    CHECK(Registry().register_weapon("orw-test", d, nullptr) == Result::InvalidField);
    d.level_name.clear();
    {
        Registry r;
        Handle h = orw::kNoWeapon;
        CHECK(r.register_weapon("orw-test", d, &h) == Result::Ok && r.grant(h) == Result::Ok);
        CHECK(r.name_with_level(h) == d.name + " V1" && r.name_with_level(h + 1).empty());
        CHECK(r.add_xp(h, 10) == Result::Ok && r.name_with_level(h) == d.name + " V2");
        CHECK(r.name(h) == d.name);
        // Too long for both: the name alone.
        d.id = "orw-test/long";
        const std::string name = std::exchange(d.name, std::string(38, 'x'));
        Handle l = orw::kNoWeapon;
        CHECK(r.register_weapon("orw-test", d, &l) == Result::Ok && r.name_with_level(l) == d.name);
        // One level: no number.
        d.id = "orw-test/one";
        d.name = name;
        const auto xp = std::exchange(d.level_xp, {});
        const auto ammo = std::exchange(d.level_max_ammo, {});
        CHECK(r.register_weapon("orw-test", d, &l) == Result::Ok && r.name_with_level(l) == name && r.level_count(l) == 1);
        d.level_xp = xp;
        d.level_max_ammo = ammo;
    }
    d.level_xp.clear();
    d.model_scale = 0.0f;
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d.model_scale = 1.0f;
    d.model_offset[0] = 11.0f;
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
    d.model_offset[0] = 0.0f;
    d.model_rotation[0] = NAN;
    CHECK_EQ_R(Registry::validate("orw-test", d), Result::InvalidField);
}

void test_buy_ammo() {
    Registry r;
    Handle a, l;
    r.register_weapon("orw-test", pulse(), &a);
    r.register_weapon("orw-test", levelled(), &l);
    r.close();
    std::int32_t rounds = 0, cost = 0;
    CHECK_EQ_R(r.buy_ammo(l, 1000), Result::NotOwned);
    r.grant(a);
    r.grant(l);
    CHECK_EQ_R(r.buy_ammo(a, 1000), Result::InvalidField);  // no price
    CHECK_EQ_R(r.buy_ammo(l, 49, &rounds, &cost), Result::NoAmmo);
    CHECK(rounds == 0 && cost == 0 && r.state(l)->ammo == 6);
    CHECK_EQ_R(r.buy_ammo(l, 175, &rounds, &cost), Result::Ok);  // 3 of the 6 that fit
    CHECK(rounds == 3 && cost == 150 && r.state(l)->ammo == 9);
    CHECK_EQ_R(r.buy_ammo(l, 100000, &rounds, &cost), Result::Ok);
    CHECK(rounds == 3 && cost == 150 && r.state(l)->ammo == 12);
    CHECK_EQ_R(r.buy_ammo(l, 100000, &rounds, &cost), Result::Ok);  // full
    CHECK(rounds == 0 && cost == 0);
}

void test_experience_save() {
    Registry r;
    Handle l;
    r.register_weapon("orw-test", levelled(), &l);
    r.close();
    r.grant(l);
    r.add_xp(l, 150);
    r.set_ammo(l, 14);
    const std::vector<std::uint8_t> saved = r.save();
    CHECK(saved.size() > 6 && saved[4] == 2 && saved[5] == 0);  // format 2

    Registry back;
    Handle l2;
    back.register_weapon("orw-test", levelled(), &l2);
    back.close();
    CHECK_EQ_R(back.load(saved), Result::Ok);
    CHECK(back.state(l2)->xp == 150 && back.state(l2)->level == 2 && back.state(l2)->ammo == 14);

    // A format 1 sidecar (0.3.x): ammo kept, XP 0, ammo clamped to level 1's cap.
    std::vector<std::uint8_t> v1 = {'O', 'R', 'W', 'S', 1, 0, 0, 0, 0, 1, 0, 0, 0};
    const std::string id = "orw-test/levelled";
    v1.push_back(static_cast<std::uint8_t>(id.size()));
    v1.insert(v1.end(), id.begin(), id.end());
    const std::uint8_t rec[] = {5, 0, 3, 14, 0, 0, 0};
    v1.insert(v1.end(), std::begin(rec), std::end(rec));
    CHECK_EQ_R(back.load(v1), Result::Ok);
    CHECK(back.state(l2)->owned && back.state(l2)->xp == 0 && back.state(l2)->level == 1);
    CHECK(back.state(l2)->ammo == 12);
}

void test_page_group_names() {
    CHECK(page_group_key("RaC3") == page_group_key(" rac-3_") && page_group_key("RaC3") != page_group_key("RaC2"));
    CHECK(page_group_key(" - ").empty());
    CHECK(valid_page_group("") && valid_page_group(std::string(kMaxPageGroup, 'x')));
    CHECK(!valid_page_group(std::string(kMaxPageGroup + 1, 'x')) && !valid_page_group("a\nb") && !valid_page_group("\xC3\xA9"));
}

}  // namespace

int main() {
    test_page_group_names();
    test_validation();
    test_registration_and_lookup();
    test_layout_hash_is_order_independent();
    test_independent_state();
    test_active_weapon();
    test_endless_and_dry_fire();
    test_observers_and_revision();
    test_save_and_load();
    test_experience_validation();
    test_experience();
    test_buy_ammo();
    test_model_validation();
    test_experience_save();
    std::printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
