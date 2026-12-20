// 0.56.0 (docs/27 step 2): custom weapons in the crates' ammo drops.
//
// The game picks a crate's ammo (PickAmmoDropItem) uniformly over the owned weapons that use
// ammo, the ones not full first, and spawns pickups (moby class 0xCDB, SpawnWeaponAmmoPickup).
// Item 33 is owned only while a custom weapon is bound, so on its own the game drops ammo only
// for that one, as one weapon. None of this is a hook point, so the tracker works on the pickups
// themselves, the first tick it sees each one:
//  - the pool is the game's, with item 33 replaced by every owned custom weapon that uses ammo
//    (not-full ones first, as the game does);
//  - a pickup the game made for 33 goes to one of the custom weapons, uniformly;
//  - a pickup made for a stock weapon goes to a custom one with the custom weapons' share of
//    the pool, so with n stock and k custom weapons each gets about the same odds;
//  - the pickup's item becomes 33 and its amount the weapon's pickup amount.
// The game then collects it as 33 (its check: ammo[33] below row 33's cap). When it does, the
// backend asks take_collected() which weapon the rise in ammo[33] is for. For a weapon not in
// hand, row 33's cap is raised while the hero is close to its pickup (from the end of a tick to
// the start of the next, like the HUD's swap) so that a full weapon in hand does not keep it on
// the ground, and the message slots name the pickup's weapon.
#pragma once

#include "core/registry.hpp"
#include "openrac/mod.hpp"

#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace ammo_drops {

constexpr int kPickupClass = 0xCDB;
constexpr std::uint32_t kMobySize = 0x100;
constexpr float kNear = 10.0f;  // world units: close enough to raise the cap for its pickup

struct Drops {
    std::function<void(const std::string&)> log;
    std::function<std::uint32_t()> held_moby;
    std::function<std::int32_t(int)> ammo;                 // g_item_ammo_counts[item]
    std::function<std::uint32_t(int, std::uint32_t)> row;  // the item's current row word
    std::function<bool(int)> owned;
    std::function<std::int32_t(orw::Handle)> pickup_amount;  // rounds per pickup for a weapon

    struct Track {
        orw::Handle target = orw::kNoWeapon;  // kNoWeapon: a stock pickup, left alone
        std::uint32_t at = 0;                 // moby address
        bool credited = false;
    };
    std::map<int, Track> tracked;  // by moby slot
    std::uint32_t loads = 0xFFFFFFFFu;
    std::mt19937 rng{0x0A33u};
    int logged = 0;

    static bool valid(std::uint32_t a) { return a >= 0x100000u && a < 0x2000000u; }

    void say(const std::string& l) {
        if (log && logged < 300) {
            ++logged;
            log(l);
        }
    }

    // The moby table's base, from the held moby (0 when there is none).
    std::uint32_t base(openrac::Mod& mod) const {
        const std::uint32_t held = held_moby();
        const int slot = held != 0 ? mod.moby_slot_of(held) : -1;
        return slot < 0 ? 0 : held - static_cast<std::uint32_t>(slot) * kMobySize;
    }

    orw::Handle choose(const orw::Registry& registry, int game_item) {
        std::vector<int> stock, stock_open;
        for (int i = 0; i < 0x38; ++i) {
            if (i == 33 || i == 0x1F || i == 0x3D || i == 0x2D || !owned(i)) continue;
            const int cap = static_cast<int>(row(i, 0x8C) >> 16);  // +0x8E
            if (cap == 0) continue;
            stock.push_back(i);
            if (ammo(i) < cap) stock_open.push_back(i);
        }
        std::vector<orw::Handle> custom, custom_open;
        for (orw::Handle h = 1; h <= registry.size(); ++h) {
            const orw::WeaponState* st = registry.state(h);
            const std::int32_t max = registry.max_ammo(h);
            if (!st->owned || max <= 0) continue;
            custom.push_back(h);
            if (st->ammo < max) custom_open.push_back(h);
        }
        const bool open = !stock_open.empty() || !custom_open.empty();
        const auto& s = open ? stock_open : stock;
        const auto& c = open ? custom_open : custom;
        if (c.empty()) return orw::kNoWeapon;
        std::uniform_int_distribution<std::size_t> pick_c(0, c.size() - 1);
        if (game_item == 33) return c[pick_c(rng)];
        std::uniform_int_distribution<std::size_t> pick_all(0, s.size() + c.size() - 1);
        return pick_all(rng) >= s.size() ? c[pick_c(rng)] : orw::kNoWeapon;
    }

    void tick(openrac::Mod& mod, const orw::Registry& registry) {
        if (!mod.has_world() || mod.loaded_level() < 0) return;
        const std::uint32_t l = mod.play_status().loads;
        if (l != loads) {
            loads = l;
            tracked.clear();
        }
        const std::uint32_t b = base(mod);
        if (b == 0) return;
        const auto mem = mod.memory();
        std::map<int, bool> live;
        for (const openrac_moby& m : mod.moby_list()) {
            if (m.oclass != kPickupClass) continue;
            const std::uint32_t at = b + static_cast<std::uint32_t>(m.slot) * kMobySize;
            if (mod.moby_slot_of(at) != m.slot) continue;
            const std::uint32_t data = mem.read<std::uint32_t>(at + 0x68);
            if (!valid(data)) continue;
            live[m.slot] = true;
            if (tracked.count(m.slot)) continue;
            Track t;
            t.at = at;
            const std::uint32_t state = mem.read<std::uint8_t>(at + 0x20);
            const std::int32_t item = mem.read<std::int32_t>(data + 0x68);
            if (state == 1 && item >= 0 && item < 0x38) {
                t.target = choose(registry, item);
                if (t.target != orw::kNoWeapon) {
                    const std::int32_t amount = pickup_amount(t.target);
                    mem.write<std::int32_t>(data + 0x68, 33);
                    mem.write<std::int32_t>(data + 0x60, amount);
                    say("ammo drops: pickup " + std::to_string(m.slot) + " (game's item " + std::to_string(item) + ") -> " +
                        registry.def(t.target)->id + ", " + std::to_string(amount) + " rounds");
                }
            }
            tracked[m.slot] = t;
        }
        for (auto it = tracked.begin(); it != tracked.end();) it = live.count(it->first) ? std::next(it) : tracked.erase(it);
    }

    // The backend's question as ammo[33] rose: a custom pickup collected since (state 2).
    orw::Handle take_collected(openrac::Mod& mod, std::int32_t* amount) {
        const auto mem = mod.memory();
        for (auto& [slot, t] : tracked) {
            if (t.target == orw::kNoWeapon || t.credited) continue;
            if (mod.moby_slot_of(t.at) != slot) continue;
            if (mem.read<std::uint8_t>(t.at + 0x20) == 2) {
                t.credited = true;
                const std::uint32_t data = mem.read<std::uint32_t>(t.at + 0x68);
                if (amount) *amount = valid(data) ? mem.read<std::int32_t>(data + 0x60) : 0;
                return t.target;
            }
        }
        return orw::kNoWeapon;
    }

    // The custom pickup on the ground nearest the hero, within kNear (kNoWeapon none); *amount
    // gets its rounds.
    orw::Handle near(openrac::Mod& mod, std::int32_t* amount) const {
        const std::uint32_t held = held_moby();
        if (held == 0) return orw::kNoWeapon;
        const auto mem = mod.memory();
        const float hx = mem.read<float>(held + 0x10), hy = mem.read<float>(held + 0x14), hz = mem.read<float>(held + 0x18);
        orw::Handle best = orw::kNoWeapon;
        float best_d = kNear;
        for (const auto& [slot, t] : tracked) {
            if (t.target == orw::kNoWeapon || t.credited || mod.moby_slot_of(t.at) != slot) continue;
            if (mem.read<std::uint8_t>(t.at + 0x20) != 1) continue;
            const float dx = mem.read<float>(t.at + 0x10) - hx, dy = mem.read<float>(t.at + 0x14) - hy,
                        dz = mem.read<float>(t.at + 0x18) - hz;
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (d < best_d) {
                best_d = d;
                best = t.target;
                const std::uint32_t data = mem.read<std::uint32_t>(t.at + 0x68);
                if (amount) *amount = valid(data) ? mem.read<std::int32_t>(data + 0x60) : 1;
            }
        }
        return best;
    }
};

}  // namespace ammo_drops
