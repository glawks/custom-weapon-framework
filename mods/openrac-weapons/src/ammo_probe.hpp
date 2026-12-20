// 0.55.0 (docs/27 step 1): a read-only probe of the crates' ammo pickups. Nothing is written.
//
// Crates call PickAmmoDropItem then SpawnWeaponAmmoPickup (moby class 0xCDB, updated by
// UpdateWeaponAmmoPickup; rac2-decomp 0030F7B0-loot-g8.c, 0031F210-g8.c, 0031F210-pickup-g8.c).
// A pickup's data (moby +0x68) holds the amount at +0x60 and the item at +0x68; its state byte
// (+0x20) is 1 on the ground and 2 once collected (flying into the hero). The probe logs each new
// pickup, the pool the game picked from, and each collect with the ammo before and after.
#pragma once

#include "openrac/mod.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <string>

namespace ammo_probe {

constexpr int kPickupClass = 0xCDB;
constexpr std::uint32_t kMobySize = 0x100;

struct Probe {
    std::function<void(const std::string&)> log;
    // Reads, given by the mod (all from the backend, read only).
    std::function<std::uint32_t()> held_moby;
    std::function<std::int32_t(int)> ammo;              // g_item_ammo_counts[item]
    std::function<std::uint32_t(int, std::uint32_t)> row; // the item's row word
    std::function<bool(int)> owned;
    std::function<std::string()> bound;                 // the bound custom weapon's id, "" none

    struct Seen {
        std::int32_t item = -1, amount = 0;
        std::uint32_t state = 0;
        std::int32_t ammo_before = 0;
    };
    std::map<int, Seen> seen;   // by slot
    int logged = 0;
    std::uint32_t loads = 0xFFFFFFFFu;

    static bool valid(std::uint32_t a) { return a >= 0x100000u && a < 0x2000000u; }

    std::string pool() const {
        std::string out, full;
        for (int i = 0; i < 0x38; ++i) {
            if (!owned(i)) continue;
            const int cap = static_cast<int>(row(i, 0x8C) >> 16);  // +0x8E u16
            if (cap == 0 || i == 0x1F || i == 0x3D || i == 0x2D) continue;
            const std::string e = std::to_string(i) + "(" + std::to_string(ammo(i)) + "/" + std::to_string(cap) + ")";
            if (ammo(i) < cap) out += " " + e;
            else full += " " + e;
        }
        return "not full:" + (out.empty() ? std::string(" none") : out) + "; full:" + (full.empty() ? std::string(" none") : full);
    }

    void tick(openrac::Mod& mod) {
        if (!mod.has_world() || mod.loaded_level() < 0 || logged > 200) return;
        const std::uint32_t l = mod.play_status().loads;
        if (l != loads) {
            loads = l;
            seen.clear();
        }
        // The moby table: base = the held moby's address minus its slot's (0x100 bytes a slot).
        const std::uint32_t held = held_moby();
        const int held_slot = held != 0 ? mod.moby_slot_of(held) : -1;
        if (held_slot < 0) return;
        const std::uint32_t base = held - static_cast<std::uint32_t>(held_slot) * kMobySize;
        const auto mem = mod.memory();
        std::map<int, bool> live;
        for (const openrac_moby& m : mod.moby_list()) {
            if (m.oclass != kPickupClass) continue;
            const std::uint32_t at = base + static_cast<std::uint32_t>(m.slot) * kMobySize;
            if (mod.moby_slot_of(at) != m.slot) continue;
            const std::uint32_t data = mem.read<std::uint32_t>(at + 0x68);
            if (!valid(data)) continue;
            live[m.slot] = true;
            const std::int32_t item = mem.read<std::int32_t>(data + 0x68);
            const std::int32_t amount = mem.read<std::int32_t>(data + 0x60);
            const std::uint32_t state = mem.read<std::uint8_t>(at + 0x20);
            auto it = seen.find(m.slot);
            if (it == seen.end()) {
                Seen s;
                s.item = item;
                s.amount = amount;
                s.state = state;
                s.ammo_before = item >= 0 && item < 56 ? ammo(item) : 0;
                seen[m.slot] = s;
                const std::uint32_t msg = item >= 0 && item < 56 ? row(item, 0x38) : 0;
                log("ammo probe: new pickup slot " + std::to_string(m.slot) + " item " + std::to_string(item) +
                    " amount " + std::to_string(amount) + " state " + std::to_string(state) + ", messages " +
                    std::to_string(static_cast<std::int16_t>(msg & 0xFFFF)) + "/" +
                    std::to_string(static_cast<std::int16_t>(msg >> 16)) + "; bound " +
                    (bound().empty() ? std::string("none") : bound()) + "; pool " + pool());
                ++logged;
                continue;
            }
            Seen& s = it->second;
            if (item != s.item) {
                log("ammo probe: slot " + std::to_string(m.slot) + " item " + std::to_string(s.item) + " -> " +
                    std::to_string(item));
                s.item = item;
                ++logged;
            }
            if (state != s.state) {
                const std::int32_t now = item >= 0 && item < 56 ? ammo(item) : 0;
                log("ammo probe: slot " + std::to_string(m.slot) + " state " + std::to_string(s.state) + " -> " +
                    std::to_string(state) + " (item " + std::to_string(item) + " ammo " +
                    std::to_string(s.ammo_before) + " -> " + std::to_string(now) + ", amount " +
                    std::to_string(amount) + ", ammo[33] " + std::to_string(ammo(33)) + ", bound " +
                    (bound().empty() ? std::string("none") : bound()) + ")");
                s.state = state;
                ++logged;
            }
            if (s.state == 1) s.ammo_before = item >= 0 && item < 56 ? ammo(item) : 0;
        }
        for (auto it = seen.begin(); it != seen.end();) {
            if (!live.count(it->first)) {
                log("ammo probe: slot " + std::to_string(it->first) + " gone");
                it = seen.erase(it);
            } else {
                ++it;
            }
        }
    }
};

}  // namespace ammo_probe
