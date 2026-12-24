// The fake game the backend's tests run on (what it models is said in proxy_backend_test.cpp).
#pragma once

#include "backend/rac2/discs.hpp"
#include "backend/rac2/proxy_backend.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace rec = orw::rac2::record;
namespace rac2 = orw::rac2;

constexpr int kProxy = orw::rac2::ProxyBackend::kProxyId;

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
