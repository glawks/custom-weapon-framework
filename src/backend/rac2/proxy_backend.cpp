#include "backend/rac2/proxy_backend.hpp"

#include "backend/rac2/discs.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace orw::rac2 {

namespace {
constexpr int kLancer = 30;
constexpr int kGravityBomb = 42;
}  // namespace

ProxyBackend::ProxyBackend(Engine& engine, bool enabled, const char* name)
    : m_engine(engine), m_enabled(enabled), m_name(name) {}

bool ProxyBackend::valid_presentation(std::uint32_t presentation) {
    const int item = look_item(presentation);
    return (item == kLancer || item == kGravityBomb) && look_versions(presentation) <= kMaxVersions;
}

bool ProxyBackend::valid_presentations(const WeaponDef& def) {
    if (!valid_presentation(def.presentation)) return false;
    for (std::uint32_t p : def.level_presentation) {
        if (p != 0 && !valid_presentation(p)) return false;
    }
    return true;
}

// An item row's icon (weapon_menu_init_slots, the HUD): u16 at +0x3C.
constexpr std::uint32_t kIconOffset = 0x3C;

int ProxyBackend::look_row(std::uint32_t presentation) const {
    int row = look_item(presentation);
    for (int i = 0; i < look_versions(presentation); ++i) {
        const auto next = static_cast<std::int16_t>(m_engine.table_u16(row, record::kNext));
        if (next <= 0 || next >= kRecordRows || next == row) break;
        row = next;
    }
    return row;
}

bool ProxyBackend::ready() const {
    return m_enabled && m_engine.level() >= 0 && m_engine.row_ready(kProxyId);
}

void ProxyBackend::logf(const char* fmt, ...) {
    char line[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    m_engine.log(line);
}

int ProxyBackend::resolve(int item) const { return item >= 0 ? item : m_engine.hand(); }

// ---- the proxy's row and bytes ----

// Makes the proxy's row a copy of the weapon's presentation row, with these changes:
//  +0x00 active stays 0: the vendor's lists, the weapon menu and the challenge-mode inventory
//        rebuild skip inactive rows, and a level start puts the wrench in hand instead of an
//        inactive item (L00_002A3B88), so a stale proxy is never made from another level's row.
//  +0x4A/+0x4C version links cleared: the proxy has no upgrade row.
//  +0x8E/+0x92 ammo capacity and starting ammo set to the custom weapon's (HUD and vendor caps).
// The source is the look's table row (its first version's, or a later one's for a look that
// changes with the weapon's level), never the player's own current row. No other row is written.
void ProxyBackend::prepare_row(const Registry& registry, Handle h) {
    const WeaponDef* def = registry.def(h);
    const std::uint32_t look = registry.presentation(h);
    const int from = look_row(look);
    m_engine.copy_table_row(from, kProxyId);
    m_menu_bound = false;  // 0.52.7: a real bind
    m_lent_row.clear();
    m_engine.set_row_u32(kProxyId, record::kExists, 0);
    m_engine.set_row_u16(kProxyId, record::kNext, 0);
    m_engine.set_row_u16(kProxyId, record::kPrev, 0);
    if (const std::uint32_t icon = icon_of(registry, h); icon != 0)
        m_engine.set_row_u16(kProxyId, kIconOffset, static_cast<std::uint16_t>(icon));
    m_engine.set_owned(kProxyId, true);
    m_bound = h;
    m_bound_look = look;
    m_bound_row = from;
    m_bound_cap = -1;  // sync_ammo writes the capacity
    sync_ammo(registry);
    logf("row %d <- copy of table row %d (look %d+%d) for %s level %u (class %u, ammo cap %d)", kProxyId, from,
         look_item(look), look_versions(look), def->id.c_str(), registry.state(h)->level,
         m_engine.row_u32(kProxyId, record::kClass), registry.max_ammo(h));
}

void ProxyBackend::sync_ammo(const Registry& registry) {
    if (m_in_save || m_ammo_paused) return;
    if (m_bound == kNoWeapon) {
        // 0.56.0: nothing bound: ammo[33] is kept at 0, the baseline a pickup's rise is read from.
        if (m_ammo_written != 0 || m_ammo_written_for != kNoWeapon) {
            if (m_engine.row_ready(kProxyId)) m_engine.set_ammo(kProxyId, 0);
            m_ammo_written = 0;
            m_ammo_written_for = kNoWeapon;
        }
        return;
    }
    const WeaponState* st = registry.state(m_bound);
    // Capacity and starting ammo in the row follow the weapon's level (HUD and vendor caps).
    const std::int32_t max = registry.max_ammo(m_bound);
    if (max != m_bound_cap) {
        const auto cap = static_cast<std::uint16_t>(std::clamp<std::int32_t>(max, 0, 0xFFFF));
        m_engine.set_row_u16(kProxyId, record::kAmmoMax, cap);
        m_engine.set_row_u16(kProxyId, record::kAmmoStart, cap);
        m_bound_cap = max;
    }
    // An endless weapon (max_ammo 0) has capacity 0 in its row, which the game reads as endless.
    const std::int32_t want = max > 0 ? st->ammo : 0;
    if (m_engine.ammo(kProxyId) != want) {
        // 0.55.3 (ammo_probe): who changed ammo[33] behind the framework's back.
        if (m_ammo_debug > 0) {
            --m_ammo_debug;
            logf("ammo debug: sync writes ammo[33] %d -> %d (last written %d for %s, bound %s)", m_engine.ammo(kProxyId),
                 want, m_ammo_written, m_ammo_written_for == m_bound ? "this weapon" : "another",
                 registry.def(m_bound)->id.c_str());
        }
        m_engine.set_ammo(kProxyId, want);
    }
    m_ammo_written = want;
    m_ammo_written_for = m_bound;
    // The proxy keeps no experience of its own.
    if (m_engine.xp(kProxyId) != 0) m_engine.set_xp(kProxyId, 0);
}

std::int32_t ProxyBackend::credit_game_ammo(Registry& registry) {
    if (!m_enabled || m_in_save || m_ammo_paused) return 0;
    if (m_ammo_debug > 0 && m_ammo_written >= 0 && m_engine.ammo(kProxyId) != m_ammo_written) {
        --m_ammo_debug;
        logf("ammo debug: credit sees ammo[33] %d, last written %d for %s", m_engine.ammo(kProxyId), m_ammo_written,
             m_ammo_written_for == m_bound ? "this weapon" : "another");
    }
    // 0.56.0: with nothing bound the baseline is the 0 unbind left (a pickup can still be
    // collected then: the game's check is only ammo[33] below row 33's cap).
    if (m_ammo_written < 0 || m_ammo_written_for != m_bound) return 0;
    const std::int32_t now = m_engine.ammo(kProxyId);
    const std::int32_t rise = now - m_ammo_written;
    if (rise <= 0) return 0;
    // Each collected custom pickup takes its own rounds; the rest is the bound weapon's.
    std::int32_t left = rise, given = 0, to_bound = 0;
    while (left > 0) {
        std::int32_t amount = 0;
        Handle target = m_pickup_target ? m_pickup_target(&amount) : kNoWeapon;
        if (target == kNoWeapon || !registry.valid(target)) break;
        const std::int32_t part = amount > 0 ? std::min(amount, left) : left;
        left -= part;
        if (target == m_bound) {
            to_bound += part;
            continue;
        }
        const std::int32_t before = registry.state(target)->ammo;
        if (registry.max_ammo(target) > 0) registry.add_ammo(target, part);
        given += registry.state(target)->ammo - before;
        logf("ammo: +%d from the game (a pickup) for %s (not in hand): %d -> %d", part, registry.def(target)->id.c_str(),
             before, registry.state(target)->ammo);
    }
    to_bound += left;
    if (to_bound > 0 && m_bound != kNoWeapon) {
        const std::int32_t before = registry.state(m_bound)->ammo;
        if (registry.max_ammo(m_bound) > 0) registry.add_ammo(m_bound, to_bound);
        given += registry.state(m_bound)->ammo - before;
        logf("ammo: +%d from the game (a pickup) for %s: %d -> %d", to_bound, registry.def(m_bound)->id.c_str(), before,
             registry.state(m_bound)->ammo);
    }
    // ammo[33] holds the bound weapon's count again (0 with nothing bound).
    const std::int32_t keep = m_bound != kNoWeapon && registry.max_ammo(m_bound) > 0 ? registry.state(m_bound)->ammo : 0;
    m_engine.set_ammo(kProxyId, keep);
    m_ammo_written = keep;
    return given;
}

void ProxyBackend::unbind() {
    if (m_bound == kNoWeapon) return;
    m_bound = kNoWeapon;
    m_bound_look = 0;
    m_bound_row = -1;
    m_engine.set_owned(kProxyId, false);
    m_engine.set_ammo(kProxyId, 0);
    m_engine.set_xp(kProxyId, 0);
    m_ammo_written = 0;  // 0.56.0: a pickup collected with nothing bound still finds its weapon
    m_ammo_written_for = kNoWeapon;
    logf("proxy %d unbound", kProxyId);
}

// ---- switching ----

Result ProxyBackend::request_hand(Registry& registry, Handle h) {
    if (!ready()) return Result::NotAvailable;
    if (h == kNoWeapon) {
        m_want = kNoWeapon;
        m_phase = Phase::Idle;
        m_restore = kNoWeapon;
        registry.set_active(kNoWeapon);
        if (m_engine.hand() == kProxyId) m_engine.equip(kWrenchId);
        unbind();
        logf("hand given back to the game");
        return Result::Ok;
    }
    if (!registry.valid(h)) return Result::Unknown;
    if (!valid_presentation(registry.presentation(h))) return Result::InvalidField;
    const WeaponState* st = registry.state(h);
    if (!st->owned) return Result::NotOwned;
    if (!st->available) return Result::NotAvailable;

    m_want = h;
    m_restore = kNoWeapon;
    if (m_engine.hand() == kProxyId && m_bound == h && m_bound_look == registry.presentation(h)) {
        // Already showing this weapon (after a flight the game puts the proxy back itself).
        m_phase = Phase::Idle;
        prepare_row(registry, h);
        return registry.set_active(h);
    }
    if (m_engine.hand() == kProxyId) {
        // The proxy is in hand with another weapon's row (or this one's old look): go through the
        // wrench so the game makes the held weapon again.
        const int made = m_engine.equip(kWrenchId);
        m_phase = Phase::Unholster;
        m_wait = kStepTimeoutTicks;
        logf("switch to %s: wrench first (equip 10 -> %d)", registry.def(h)->id.c_str(), made);
        return Result::Ok;
    }
    start_equip(registry);
    return Result::Ok;
}

void ProxyBackend::start_equip(Registry& registry) {
    prepare_row(registry, m_want);
    const int made = m_engine.equip(kProxyId);
    m_phase = Phase::Equip;
    m_wait = kStepTimeoutTicks;
    logf("switch to %s: equip %d -> %d", registry.def(m_want)->id.c_str(), kProxyId, made);
}

void ProxyBackend::fail(Registry& registry, const char* why) {
    logf("switch to %s FAILED: %s (hand %d, held class %d)",
         m_want != kNoWeapon ? registry.def(m_want)->id.c_str() : "none", why, m_engine.hand(),
         m_engine.held_class());
    if (m_restoring != kNoWeapon && m_restoring == m_want && m_restore_tries > 0) {
        m_restore = m_restoring;
        m_restore_in = kRestoreRetryTicks;
        logf("will try %s again (%d tries left)", registry.def(m_restore)->id.c_str(), m_restore_tries);
    }
    m_restoring = kNoWeapon;
    m_phase = Phase::Idle;
    m_want = kNoWeapon;
    registry.set_active(kNoWeapon);
    if (m_engine.hand() != kProxyId) unbind();
}

Handle ProxyBackend::in_hand() const {
    if (!m_enabled || m_phase != Phase::Idle) return kNoWeapon;
    return m_engine.hand() == kProxyId ? m_bound : kNoWeapon;
}

void ProxyBackend::tick(Registry& registry) {
    if (!m_enabled) return;
    credit_game_ammo(registry);  // 0.55.2 (also called by the mod before tick)
    const int level = m_engine.level();
    if (level < 0 || !m_engine.row_ready(kProxyId)) return;

    ++m_tick;
    const int hand = m_engine.hand();
    const bool entered = hand == kProxyId && m_last_hand != kProxyId;

    // Shots no kill can come from any more: ended past the grace, or flying for over a minute.
    m_shots.erase(std::remove_if(m_shots.begin(), m_shots.end(),
                                 [this](const Shot& s) {
                                     return s.ended >= 0 ? m_tick - s.ended > kShotGraceTicks
                                                         : m_tick - s.fired > 3600;
                                 }),
                  m_shots.end());
    m_hit_notes.erase(std::remove_if(m_hit_notes.begin(), m_hit_notes.end(),
                                     [this](const HitNote& n) { return m_tick - n.tick > kHitCreditTicks; }),
                      m_hit_notes.end());

    // A new level (or the same one after a death): every row was loaded again, so the proxy's
    // row is the borrowed id's own until it is prepared again. The game has put the wrench in
    // hand (the row is inactive); put the weapon that was in hand back once the level settles.
    if (level != m_level) {
        logf("level %d -> %d (hand %d, bound %s)", m_level, level, hand,
             m_bound != kNoWeapon ? registry.def(m_bound)->id.c_str() : "none");
        m_level = level;
        if (m_phase != Phase::Idle) {
            m_phase = Phase::Idle;
            logf("switch interrupted by the level change");
        }
        // A weapon still waiting to be put back (a flight: the ship level in between) stays the
        // one to put back.
        if (registry.active() != kNoWeapon) m_restore = registry.active();
        m_restore_in = kRestoreDelayTicks;
        m_restore_tries = kRestoreTries;
        registry.set_active(kNoWeapon);
        m_shots.clear();  // the level's mobys are gone
        m_hit_notes.clear();
        m_last_fired = kNoWeapon;
        if (m_bound != kNoWeapon) prepare_row(registry, m_bound);
    }

    // Repair the row if something reloaded it (the class no longer matches the look's row).
    if (m_bound != kNoWeapon && m_bound_row >= 0 &&
        m_engine.row_u32(kProxyId, record::kClass) != m_engine.table_u32(m_bound_row, record::kClass)) {
        logf("row %d was reloaded: preparing it again", kProxyId);
        prepare_row(registry, m_bound);
    }

    // A level-up changed the bound weapon's look: show the new one (through the wrench when it is
    // in hand, so the game makes the held weapon again).
    if (m_bound != kNoWeapon && m_phase == Phase::Idle && registry.presentation(m_bound) != m_bound_look) {
        if (hand == kProxyId && registry.active() == m_bound) {
            logf("%s changed its look: switching to it again", registry.def(m_bound)->id.c_str());
            request_hand(registry, m_bound);
        } else if (hand != kProxyId) {
            prepare_row(registry, m_bound);
        }
    }

    // Put the weapon back once the level has settled, and only where the hero holds weapons: the
    // game has put either the wrench in hand (it swaps an inactive item for it) or, after a
    // flight, the proxy itself. Anything else (the ship's own weapon, an empty hand in a cutscene)
    // waits, through the next level change if need be.
    // 0.18.0: only once the player is in control (an intro cutscene can outlast the delay), and
    // tried again if the request or the switch fails.
    if (m_restore != kNoWeapon && m_phase == Phase::Idle) {
        if (m_restore_in > 0) {
            --m_restore_in;
        } else if (m_settled && (hand == kProxyId || hand == kWrenchId)) {
            const Handle h = m_restore;
            m_restore = kNoWeapon;
            --m_restore_tries;
            const Result r = request_hand(registry, h);
            logf("put %s back in hand after the level start (hand %d): %s", registry.def(h)->id.c_str(), hand,
                 to_string(r));
            if (r == Result::Ok) {
                m_restoring = h;
            } else if (m_restore_tries > 0) {
                m_restore = h;
                m_restore_in = kRestoreRetryTicks;
            }
        }
    }

    switch (m_phase) {
    case Phase::Unholster:
        if (hand != kProxyId) {
            logf("wrench step done (hand %d)", hand);
            start_equip(registry);
        } else if (--m_wait <= 0) {
            fail(registry, "the proxy did not leave the hand");
        } else if (m_wait % 15 == 0) {
            m_engine.equip(kWrenchId);  // asked again: a cutscene may have refused the request
        }
        break;
    case Phase::Equip:
        if (hand == kProxyId) {
            m_phase = Phase::Idle;
            m_restoring = kNoWeapon;
            const Result r = registry.set_active(m_want);
            logf("%s in hand (held class %d, row class %u, ammo %d): %s", registry.def(m_want)->id.c_str(),
                 m_engine.held_class(), m_engine.row_u32(kProxyId, record::kClass), m_engine.ammo(kProxyId),
                 to_string(r));
        } else if (--m_wait <= 0) {
            fail(registry, "the proxy never reached the hand");
        } else if (m_wait % 15 == 0) {
            m_engine.equip(kProxyId);
        }
        break;
    case Phase::Idle:
        // The player put something else in hand (quick select, the menu): no custom weapon is
        // active, but the binding stays so the HUD and ammo stay right if it comes back.
        if (registry.active() != kNoWeapon && hand != kProxyId) {
            logf("hand %d: %s no longer in hand", hand, registry.def(registry.active())->id.c_str());
            registry.set_active(kNoWeapon);
            m_want = kNoWeapon;
        } else if (entered && registry.active() == kNoWeapon && m_bound != kNoWeapon &&
                   m_restore == kNoWeapon) {
            // The game put the proxy in hand by itself (the menu cannot): the bound weapon is in
            // hand again.
            const Result r = registry.set_active(m_bound);
            m_want = m_bound;
            logf("the game put %d back in hand: %s is active: %s", kProxyId, registry.def(m_bound)->id.c_str(),
                 to_string(r));
        }
        break;
    }

    if (hand != m_last_hand) {
        logf("hand %d -> %d (held class %d)", m_last_hand, hand, m_engine.held_class());
        m_last_hand = hand;
    }

    update_model(registry, hand);
    sync_ammo(registry);
}

// ---- the weapon's own model ----

void ProxyBackend::model_matrix(const WeaponDef& def, float out[16], std::size_t level) {
    constexpr float kRad = 3.14159265358979f / 180.0f;
    const float cx = std::cos(def.model_rotation[0] * kRad), sx = std::sin(def.model_rotation[0] * kRad);
    const float cy = std::cos(def.model_rotation[1] * kRad), sy = std::sin(def.model_rotation[1] * kRad);
    const float cz = std::cos(def.model_rotation[2] * kRad), sz = std::sin(def.model_rotation[2] * kRad);
    // R = Rz * Ry * Rx (about x first), times the scale; row-major r[row][col].
    const float r[3][3] = {
        {cz * cy, cz * sy * sx - sz * cx, cz * sy * cx + sz * sx},
        {sz * cy, sz * sy * sx + cz * cx, sz * sy * cx - cz * sx},
        {-sy, cy * sx, cy * cx},
    };
    const float k = def.model_scale_at(level);
    for (int col = 0; col < 3; ++col) {
        for (int row = 0; row < 3; ++row) out[col * 4 + row] = r[row][col] * k;
        out[col * 4 + 3] = 0.0f;
    }
    out[12] = def.model_offset[0];
    out[13] = def.model_offset[1];
    out[14] = def.model_offset[2];
    out[15] = 1.0f;
}

void ProxyBackend::drop_model() {
    if (!m_prop_shown) return;
    if (m_prop >= 0) m_engine.prop_hide(m_prop, true);
    m_engine.hide_held(false);
    m_prop_shown = false;
    m_prop_on = 0;
    logf("model taken out of the hand");
}

// The bound weapon's model replaces the presentation's held moby while the proxy is in hand and
// the game has made the held moby from the proxy's row (its class matches); otherwise the game's
// own look shows. A model the port refuses is not asked for again this load (the look stays).
void ProxyBackend::update_model(const Registry& registry, int hand) {
    const std::uint32_t loads = m_engine.loads();
    if (loads != m_prop_loads) {
        // A new load: the props and the held moby went with the last one.
        m_prop_loads = loads;
        m_prop = -1;
        m_props.clear();
        m_prop_failed = false;
        m_prop_shown = false;
        m_prop_on = 0;
        m_attach_wait = 0;
        m_attach_refused = false;
    }
    const WeaponDef* def = m_bound != kNoWeapon ? registry.def(m_bound) : nullptr;
    const std::size_t level = def != nullptr ? registry.state(m_bound)->level : 1;
    const std::string model = def != nullptr ? def->model_at(level) : std::string();
    const bool want = !model.empty() && hand == kProxyId && m_phase == Phase::Idle &&
                      registry.active() == m_bound && m_engine.held_moby() != 0 &&
                      static_cast<std::uint32_t>(m_engine.held_class()) == m_engine.row_u32(kProxyId, record::kClass);
    if (!want) {
        drop_model();
        return;
    }
    if (m_prop_model != model) {
        // Another weapon's or level's: its prop is kept, hidden, for when it is wanted again.
        drop_model();
        m_prop = -1;
        m_prop_failed = false;
    }
    if (m_prop < 0) {
        if (m_prop_failed) return;
        m_prop_model = model;
        const auto made = m_props.find(model);
        m_prop = made != m_props.end() ? made->second : m_engine.prop_create(model);
        if (m_prop < 0) {
            m_prop_failed = true;
            logf("model %s refused (%d): %s keeps its stock look this level", model.c_str(), m_prop,
                 def->id.c_str());
            return;
        }
        if (made == m_props.end()) logf("model %s made (prop %d)", model.c_str(), m_prop);
        m_props[model] = m_prop;
    }
    const std::uint32_t held = m_engine.held_moby();
    float offset[16];
    model_matrix(*def, offset, level);
    if (m_prop_shown && held == m_prop_on && m_prop_for == m_bound &&
        std::equal(offset, offset + 16, m_prop_offset)) {
        return;
    }
    if (m_attach_wait > 0) {
        --m_attach_wait;
        return;
    }
    if (!m_engine.prop_attach_hand(m_prop, offset)) {
        // Tried again once a second, logged once a load (0.5.0 logged it every tick).
        if (!m_attach_refused) logf("model: attach to the hand refused (held class %d): the stock look stays", m_engine.held_class());
        m_attach_refused = true;
        m_attach_wait = 60;
        drop_model();
        return;
    }
    m_attach_refused = false;
    m_engine.hide_held(true);
    m_engine.prop_hide(m_prop, false);
    m_prop_shown = true;
    m_prop_on = held;
    m_prop_for = m_bound;
    std::copy(offset, offset + 16, m_prop_offset);
    logf("model %s in the hand of %s (held class %d)", model.c_str(), def->id.c_str(), m_engine.held_class());
}

void ProxyBackend::reset() {
    // A save was loaded or a new game started: the game's bytes are the save's (the save hook
    // kept the proxy's out of it), so only this side's state goes.
    m_bound = kNoWeapon;
    m_bound_look = 0;
    m_bound_row = -1;
    m_want = kNoWeapon;
    m_restore = kNoWeapon;
    m_restoring = kNoWeapon;
    m_phase = Phase::Idle;
    m_level = -100;
    m_shots.clear();
    m_quick_weapon.fill(kNoWeapon);
    m_quick_given.clear();
    ++m_quick_rev;
    drop_model();
    logf("reset for a new game or a loaded save");
}

// ---- hooks ----

void ProxyBackend::before_take_ammo(Registry& registry, int item) {
    if (!m_enabled || m_bound == kNoWeapon || resolve(item) != kProxyId) return;
    credit_game_ammo(registry);  // 0.55.2: a pickup this tick, before the shot's sync
    const Result r = registry.fire(m_bound);
    note_fired(m_bound);
    if (r != Result::Ok) {
        logf("shot of %s while it could not fire: %s", registry.def(m_bound)->id.c_str(), to_string(r));
    }
}

void ProxyBackend::after_take_ammo(Registry& registry, int item) {
    if (!m_enabled || resolve(item) != kProxyId) return;
    sync_ammo(registry);
}

bool ProxyBackend::block_level_up(const Registry&, int item) const {
    return m_enabled && item == kProxyId;
}

// ---- kill credit ----

std::size_t ProxyBackend::shots_in_flight() const {
    return static_cast<std::size_t>(
        std::count_if(m_shots.begin(), m_shots.end(), [](const Shot& s) { return s.ended < 0; }));
}

void ProxyBackend::shot_fired(const Registry& registry, int item, std::uint32_t key, bool has_moby) {
    if (!m_enabled || !has_moby) return;
    Handle weapon = kNoWeapon;
    int credits = item;
    if (item == kProxyId) {
        // The game reports a custom weapon's shot as the proxy (PAL run 1), but its kill raises
        // the look's real item's experience (the stock code credits its own id).
        weapon = m_bound;
        if (weapon == kNoWeapon) return;
        credits = look_item(m_bound_look);
    } else if (m_bound != kNoWeapon && m_engine.hand() == kProxyId && item == look_item(m_bound_look)) {
        weapon = m_bound;  // the look's code fires its own item's shot (in-game test, run 1)
    } else if (item != kLancer && item != kGravityBomb) {
        return;  // a weapon no custom weapon looks like: its kills are never ours
    }
    if (m_shots.size() >= kMaxShots) m_shots.erase(m_shots.begin());
    m_shots.push_back({key, item, credits, weapon, m_tick, -1});
    if (weapon != kNoWeapon) {
        logf("shot %u (item %d, credits %d) is %s's", key, item, credits, registry.def(weapon)->id.c_str());
    }
}

void ProxyBackend::shot_ended(const Registry& registry, std::uint32_t key, int item, int reason) {
    for (Shot& s : m_shots) {
        if (s.key == key && s.item == item && s.ended < 0) {
            s.ended = m_tick;
            if (s.weapon != kNoWeapon) {
                logf("shot %u of %s ended (reason %d) after %ld ticks", key, registry.def(s.weapon)->id.c_str(), reason,
                     m_tick - s.fired);
            }
            return;
        }
    }
}

// Who made a kill that raised `item`'s experience. The game posts the death while the killing
// shot still flies (its end is told after the tick), so a shot in flight comes first: the oldest,
// which lands first. Then the shot that ended last (a blast it left). With no shot: the Lancer
// look has none, so a gain on the proxy is the weapon bound to it.
Handle ProxyBackend::earner(int item) const {
    const Shot* best = nullptr;
    for (const Shot& s : m_shots) {
        if (s.credits != item || s.ended >= 0) continue;
        if (!best || s.fired < best->fired) best = &s;
    }
    if (!best) {
        for (const Shot& s : m_shots) {
            if (s.credits != item || s.ended < 0 || m_tick - s.ended > kShotGraceTicks) continue;
            if (!best || s.ended > best->ended || (s.ended == best->ended && s.fired > best->fired)) best = &s;
        }
    }
    if (best) return best->weapon;
    if (item == kProxyId) {
        // 0.58.0: a custom fire weapon's shots are its mod's, never followed here; its kill goes
        // to the custom weapon that fired last, not to the one in hand after a switch.
        if (m_last_fired != kNoWeapon && m_tick - m_last_fired_tick <= kShotGraceTicks) return m_last_fired;
        return m_bound;
    }
    if (m_bound != kNoWeapon && m_engine.hand() == kProxyId && item == look_item(m_bound_look)) return m_bound;
    return kNoWeapon;
}

void ProxyBackend::note_hit(Handle weapon, int victim_slot) {
    if (!m_enabled || weapon == kNoWeapon || victim_slot < 0) return;
    const HitNote note{victim_slot, weapon, m_engine.hand(), m_tick};
    for (HitNote& n : m_hit_notes) {
        if (n.victim == victim_slot) {
            n = note;  // the last custom hit on it counts
            return;
        }
    }
    if (m_hit_notes.size() >= kMaxHitNotes) m_hit_notes.erase(m_hit_notes.begin());
    m_hit_notes.push_back(note);
}

void ProxyBackend::note_fired(Handle weapon) {
    if (!m_enabled || weapon == kNoWeapon) return;
    m_last_fired = weapon;
    m_last_fired_tick = m_tick;
}

void ProxyBackend::before_record_death(std::uint32_t moby, int victim_slot) {
    if (!m_enabled || m_in_death) return;
    m_death_slot = victim_slot;
    for (std::size_t i = 0; i < kWatchedXp.size(); ++i) m_xp_before[i] = m_engine.xp(kWatchedXp[i]);
    for (int i = 0; i < kItems; ++i) m_all_xp_before[static_cast<std::size_t>(i)] = m_engine.xp(i);
    m_death_item = m_engine.death_record_item(moby, &m_death_attacker);
    m_in_death = true;
}

void ProxyBackend::after_record_death(Registry& registry) {
    if (!m_enabled || !m_in_death) return;
    m_in_death = false;
    // Diagnostics: with a custom weapon bound, a kill whose experience went to no watched item
    // (or also to another item) is logged with the damage record the game read.
    if (m_bound != kNoWeapon && (m_engine.hand() == kProxyId || !m_shots.empty())) {
        bool watched = false;
        std::string others;
        for (int i = 0; i < kItems; ++i) {
            const std::int32_t gain = m_engine.xp(i) - m_all_xp_before[static_cast<std::size_t>(i)];
            if (gain == 0) continue;
            if (std::find(kWatchedXp.begin(), kWatchedXp.end(), i) != kWatchedXp.end()) {
                if (gain > 0) watched = true;
                continue;
            }
            others += " xp[" + std::to_string(i) + "]" + (gain > 0 ? "+" : "") + std::to_string(gain);
        }
        if (!watched || !others.empty()) {
            logf("death: record item %d, hit by class %d, hand %d, bound %s, %zu shots; watched gain %s; other gains:%s",
                 m_death_item, m_death_attacker, m_engine.hand(), registry.def(m_bound)->id.c_str(), m_shots.size(),
                 watched ? "yes" : "none", others.empty() ? " none" : others.c_str());
        }
    }
    // 0.58.0: a custom weapon's mod posted the last hit on this enemy (note_hit): the gain on the
    // item the game credited for that hit is that weapon's, whatever is in hand now.
    int hit_item = -1;
    if (m_death_slot >= 0) {
        for (auto it = m_hit_notes.begin(); it != m_hit_notes.end(); ++it) {
            if (it->victim != m_death_slot || m_tick - it->tick > kHitCreditTicks) continue;
            const HitNote note = *it;
            m_hit_notes.erase(it);
            if (note.credit_item < 0 || note.credit_item >= kItems || !registry.def(note.weapon)) break;
            const std::int32_t before = m_all_xp_before[static_cast<std::size_t>(note.credit_item)];
            const std::int32_t gain = m_engine.xp(note.credit_item) - before;
            if (gain <= 0) break;
            hit_item = note.credit_item;
            const WeaponDef* def = registry.def(note.weapon);
            const double scaled = std::floor(static_cast<double>(gain) * def->xp_scale + 0.5);
            const auto amount = static_cast<std::uint32_t>(std::clamp(scaled, 0.0, 4294967295.0));
            std::uint32_t levels = 0;
            const Result r = registry.add_xp(note.weapon, amount, &levels);
            m_engine.set_xp(note.credit_item, before);
            const WeaponState* st = registry.state(note.weapon);
            logf("kill: xp[%d] +%d -> %s +%u (its hit %ld ticks before; now %u, level %u%s): %s", note.credit_item,
                 gain, def->id.c_str(), amount, m_tick - note.tick, st->xp, st->level, levels ? ", LEVEL UP" : "",
                 to_string(r));
            break;
        }
    }
    for (std::size_t i = 0; i < kWatchedXp.size(); ++i) {
        const int item = kWatchedXp[i];
        if (item == hit_item) continue;
        const std::int32_t before = m_xp_before[i];
        const std::int32_t gain = m_engine.xp(item) - before;
        if (gain <= 0) continue;
        const Handle h = earner(item);
        if (m_shots.empty()) {
            logf("kill: xp[%d] +%d, no shots followed (hand %d)", item, gain, m_engine.hand());
        } else {
            for (const Shot& s : m_shots) {
                logf("kill: xp[%d] +%d, shot %u credits %d %s %ld ticks (%s)", item, gain, s.key, s.credits,
                     s.ended < 0 ? "flying" : "ended", s.ended < 0 ? m_tick - s.fired : m_tick - s.ended,
                     s.weapon != kNoWeapon ? registry.def(s.weapon)->id.c_str() : "real");
            }
        }
        if (h == kNoWeapon) {
            if (item == kProxyId) {
                m_engine.set_xp(item, before);
                logf("kill: xp[%d] +%d with no weapon bound: dropped", item, gain);
            } else {
                logf("kill: xp[%d] +%d: the real weapon's", item, gain);
            }
            continue;
        }
        const WeaponDef* def = registry.def(h);
        const double scaled = std::floor(static_cast<double>(gain) * def->xp_scale + 0.5);
        const auto amount = static_cast<std::uint32_t>(std::clamp(scaled, 0.0, 4294967295.0));
        std::uint32_t levels = 0;
        const Result r = registry.add_xp(h, amount, &levels);
        m_engine.set_xp(item, before);
        const WeaponState* st = registry.state(h);
        logf("kill: xp[%d] +%d -> %s +%u (now %u, level %u%s): %s", item, gain, def->id.c_str(), amount, st->xp,
             st->level, levels ? ", LEVEL UP" : "", to_string(r));
    }
}

bool ProxyBackend::fire_blocked(const Registry& registry) const {
    if (!m_enabled || m_bound == kNoWeapon) return false;
    if (m_phase != Phase::Idle) return m_engine.hand() == kProxyId;
    if (m_engine.hand() != kProxyId) return false;
    // A weapon that fires its own shots never lets the look's weapon fire.
    if (registry.def(m_bound)->flags & kFlagCustomFire) return true;
    return registry.can_fire(m_bound) != Result::Ok;
}

bool ProxyBackend::in_hand(Handle h) const {
    return m_enabled && h != kNoWeapon && m_bound == h && m_phase == Phase::Idle && m_engine.hand() == kProxyId;
}

Result ProxyBackend::custom_shot(Registry& registry, Handle h) {
    if (!in_hand(h)) return Result::NotAvailable;
    credit_game_ammo(registry);  // 0.55.2
    const Result r = registry.fire(h);
    if (r == Result::Ok) {
        sync_ammo(registry);
        note_fired(h);
    }
    return r;
}

bool ProxyBackend::model_animate(Handle h, int clip, float seconds, bool loop) {
    if (!in_hand(h) || !m_prop_shown || m_prop < 0 || m_prop_for != h) return false;
    return m_engine.prop_animate(m_prop, clip, seconds, loop);
}

bool ProxyBackend::model_frame(Handle h, float out[16]) const {
    if (!in_hand(h) || !m_prop_shown || m_prop < 0 || m_prop_for != h) return false;
    return m_engine.prop_frame(m_prop, out);
}

void ProxyBackend::before_game_save(Registry& registry) {
    if (!m_enabled || m_in_save) return;
    // 0.55.2: the game serializes its save data during play too (many times a second); its
    // after_game_save sync would otherwise write a pickup's rounds away before on_tick sees them.
    credit_game_ammo(registry);
    m_in_save = true;
    m_saved_owned = m_engine.owned(kProxyId);
    m_saved_ammo = m_engine.ammo(kProxyId);
    m_ammo_written = -1;
    // The hand's slot too: a save made with the proxy in hand would otherwise load with 33 in hand
    // before anything is bound, and the game would make the borrowed id's own class (2076, a cut
    // weapon with no code: in-game run 2 logged a call to a missing function right then).
    m_saved_hand_slot = m_engine.equip_slot(0);
    if (m_saved_hand_slot == kProxyId) m_engine.set_equip_slot(0, kWrenchId);
    // And the item held before it (0.10.1: a save loaded with 33 there put 33 in hand at the level
    // start, class 2076, the missing-function error).
    m_saved_last_held = m_engine.last_held() == kProxyId;
    if (m_saved_last_held) m_engine.set_last_held(kWrenchId);
    // The quick select too: a save loads before anything is bound.
    m_saved_quick = 0;
    for (int i = 0; i < Engine::kQuickSlots; ++i) {
        if (m_engine.quick_slot(i) == kProxyId) {
            m_saved_quick |= 1u << i;
            m_engine.set_quick_slot(i, 0);
        }
    }
    m_engine.set_owned(kProxyId, false);
    m_engine.set_ammo(kProxyId, 0);
    m_engine.set_xp(kProxyId, 0);
}

std::array<std::string, 8> ProxyBackend::quick_ids(const Registry& registry) const {
    // 0.11.4: a load's slots not put back yet are still the save's.
    if (m_quick_restore) return m_quick_restore_ids;
    std::array<std::string, 8> out;
    for (int i = 0; i < Engine::kQuickSlots; ++i) {
        if (registry.valid(m_quick_weapon[i])) out[i] = registry.def(m_quick_weapon[i])->id;
    }
    return out;
}

void ProxyBackend::restore_quick(const std::array<std::string, 8>& ids) {
    m_quick_restore_ids = ids;
    m_quick_restore = true;
}

int ProxyBackend::quick_slot_of_proxy() const {
    for (int i = 0; i < Engine::kQuickSlots; ++i) {
        if (m_engine.quick_slot(i) == kProxyId) return i;
    }
    return -1;
}

void ProxyBackend::follow_wheel(Registry& registry) {
    // 0.10.1: the game's wheel does not call Item_Equip (NTSC-U run, 0.10.0), so follow the slot
    // the wheel closed on. 0.15.1: the game also moves that selection when something else equips
    // an item (a pick on the Weapons screen set it to the first slot of 33, and the framework then
    // switched to that slot's weapon), so a change counts only when the wheel's close stamp moves
    // too (within 10 ticks). Where the stamp is not known, every change counts, as before.
    // 0.53.0: the slot's weapon is taken from the last tick's map (m_prev_quick): a wheel with
    // more pages (EQS) puts its first page back as the wheel closes, maybe before this tick.
    const int sel = m_engine.wheel_selection();
    const int stamp = m_engine.wheel_close_stamp();
    const auto weapon_at = [this](int s) { return s >= 0 && s < 8 ? m_prev_quick[s] : kNoWeapon; };
    if (m_stamp_used == -2) m_stamp_used = stamp;
    if (sel != m_wheel_last) {
        if (m_wheel_last != -2) logf("wheel selection %d -> %d", m_wheel_last, sel);
        const bool first = m_wheel_last == -2;
        m_wheel_last = sel;
        if (!first) {
            m_wheel_pending = sel;
            m_wheel_pending_h = weapon_at(sel);
            m_wheel_wait = 10;
        }
    } else if (m_quick_claimed && m_wheel_pending == -2 && stamp != -1 && stamp != m_stamp_used &&
               sel >= 0 && sel < 8) {
        // 0.53.0: with pages, the same slot number on another page is another weapon.
        logf("wheel closed on slot %d again", sel);
        m_wheel_pending = sel;
        m_wheel_pending_h = weapon_at(sel);
        m_wheel_wait = 10;
    }
    if (m_wheel_pending == -2) {
        m_stamp_used = stamp;
        return;
    }
    if (stamp == -1 || stamp != m_stamp_used) {
        m_stamp_used = stamp;
        const int pending = m_wheel_pending;
        m_wheel_pending = -2;
        act_on_wheel(registry, pending, m_wheel_pending_h);
    } else if (--m_wheel_wait <= 0) {
        logf("wheel selection %d not from the wheel: ignored", m_wheel_pending);
        m_wheel_pending = -2;
    }
}

// The wheel closed on slot `sel`: when it is a custom weapon's slot, bind that weapon before the
// game makes the held moby, or, if the proxy is in hand already with another weapon's row,
// switch to it through the wrench.
void ProxyBackend::act_on_wheel(Registry& registry, int sel, Handle h) {
    // 0.53.0: h is the slot's weapon when the wheel closed. The slot itself may hold something
    // else by now (a page put back), so the item it closed on is checked only without a claim.
    const bool slot_ok = m_quick_claimed ? true : m_engine.quick_slot(sel) == kProxyId;
    if (m_quick_on && h != kNoWeapon && registry.valid(h) && slot_ok && m_phase == Phase::Idle &&
        registry.state(h)->owned && registry.state(h)->available &&
        (h != m_bound || m_bound_look != registry.presentation(h))) {
        if (m_engine.hand() == kProxyId) {
            logf("wheel slot %d is %s: switching to it", sel, registry.def(h)->id.c_str());
            request_hand(registry, h);
        } else {
            logf("wheel slot %d is %s: bound before the game equips it", sel, registry.def(h)->id.c_str());
            prepare_row(registry, h);
        }
    }
}

// The icon a weapon is shown with: its own installed one for this level, or its look row's.
std::uint32_t ProxyBackend::icon_of(const Registry& registry, Handle h) const {
    if (h < m_own_icons.size() && m_own_icons[h].icon != 0 && m_own_icons[h].loads == m_engine.loads())
        return m_own_icons[h].icon;
    const int row = look_row(registry.presentation(h));
    return row < 0 ? 0 : m_engine.table_u16(row, kIconOffset);
}

void ProxyBackend::set_icon(const Registry& registry, Handle h, std::uint32_t icon) {
    if (m_own_icons.size() <= h) m_own_icons.resize(h + 1);
    m_own_icons[h] = {icon, m_engine.loads()};
    logf("%s shows icon %u%s", registry.def(h)->id.c_str(), icon, icon == 0 ? " (its look's)" : "");
    // The bound weapon's row draws the HUD's picture of the weapon in hand too.
    if (h == m_bound && m_engine.row_ready(kProxyId)) {
        const std::uint32_t want = icon_of(registry, h);
        if (want != 0) m_engine.set_row_u16(kProxyId, kIconOffset, static_cast<std::uint16_t>(want));
    }
}

// Phase 5 step 4: the wheel draws every slot of 33 with the proxy row's icon (the bound weapon's).
// Give each such slot the icon of its own weapon's look row instead, in the wheel's cache, which
// the game fills again whenever it sets the wheel up, so this runs each tick.
void ProxyBackend::show_icons(const Registry& registry) {
    if (!m_quick_on) return;
    for (int i = 0; i < Engine::kQuickSlots; ++i) {
        const Handle h = m_quick_weapon[i];
        if (h == kNoWeapon || !registry.valid(h)) continue;
        int item = 0;
        std::uint32_t icon = 0;
        if (!m_engine.quick_icon(i, &item, &icon) || item != kProxyId) continue;
        const std::uint32_t want = icon_of(registry, h);
        if (want == 0 || want == 0xEA7E || want == icon) continue;
        m_engine.set_quick_icon(i, want);
        if (!m_icon_logged) {
            m_icon_logged = true;
            logf("quick select: slot %d shows the icon of %s (%u, was %u)", i, registry.def(h)->id.c_str(), want, icon);
        }
    }
}

void ProxyBackend::sync_quick_select(Registry& registry, bool settled) {
    m_settled = settled;
    if (!m_enabled || m_in_save) return;
    if (m_engine.level() < 0 || !m_engine.row_ready(kProxyId)) return;
    // 0.11.4: outside play (menus, a load, a level change) the game empties and refills the slots
    // by itself. Only the wheel is followed then: a slot is never forgotten, restored or given.
    if (!settled) {
        follow_wheel(registry);
        show_icons(registry);
        m_prev_quick = m_quick_weapon;
        return;
    }
    if (m_quick_restore) {
        m_quick_restore = false;
        for (int i = 0; i < Engine::kQuickSlots; ++i) {
            const Handle h = registry.find(m_quick_restore_ids[i]);
            if (h == kNoWeapon || !m_quick_on || !registry.state(h)->owned) continue;
            // Empty, or 33 already (a save that kept it): anything else is the player's.
            if (m_engine.quick_slot(i) != 0 && m_engine.quick_slot(i) != kProxyId) continue;
            m_engine.set_quick_slot(i, kProxyId);
            m_quick_weapon[i] = h;
            if (m_quick_given.size() <= h) m_quick_given.resize(h + 1, 0);
            m_quick_given[h] = 1;
            logf("quick select: %s back in slot %d from the save", registry.def(h)->id.c_str(), i);
        }
    }
    bool bound_has_slot = false;
    for (int i = 0; i < Engine::kQuickSlots; ++i) {
        const Handle h = m_quick_weapon[i];
        const int id = m_engine.quick_slot(i);
        if (h == kNoWeapon) {
            // A proxy slot nobody assigned (or a weapon switched off): it may not stay.
            if (id == kProxyId && m_bound == kNoWeapon) m_engine.set_quick_slot(i, 0);
            continue;
        }
        if (id != kProxyId || !m_quick_on || !registry.valid(h) || !registry.state(h)->owned) {
            // The player put something else there, or the weapon is gone.
            if (id == kProxyId) m_engine.set_quick_slot(i, 0);
            logf("quick select: slot %d forgets %s", i, registry.valid(h) ? registry.def(h)->id.c_str() : "?");
            m_quick_weapon[i] = kNoWeapon;
            ++m_quick_rev;
            continue;
        }
        if (h == m_bound) bound_has_slot = true;
    }
    follow_wheel(registry);
    show_icons(registry);
    m_prev_quick = m_quick_weapon;
    // 0.11.1: the wheel draws a slot of an item that is not owned as empty, and 33 is only owned
    // while something is bound. After a load nothing is, so the restored slots looked empty until
    // a weapon was put in hand from the menu. Bind the first slot's weapon (row only, nothing is
    // equipped) so they show at once.
    if (m_bound == kNoWeapon && m_quick_on && m_phase == Phase::Idle && m_engine.hand() != kProxyId) {
        for (int i = 0; i < Engine::kQuickSlots; ++i) {
            const Handle h = m_quick_weapon[i];
            if (h != kNoWeapon && m_engine.quick_slot(i) == kProxyId && registry.state(h)->owned &&
                registry.state(h)->available) {
                logf("quick select: %s bound so its slots show", registry.def(h)->id.c_str());
                prepare_row(registry, h);
                break;
            }
        }
    }
    // A weapon gets a slot by itself once (a save load starts again), so a slot the player
    // clears stays clear.
    if (m_bound != kNoWeapon && m_quick_given.size() <= m_bound) m_quick_given.resize(m_bound + 1, 0);
    if (bound_has_slot) m_quick_given[m_bound] = 1;
    if (!m_quick_on || m_bound == kNoWeapon || m_quick_given[m_bound] || !m_engine.owned(kProxyId)) return;
    if (m_quick_claimed) return;  // 0.53.0: the claimant places it (on one of its pages)
    m_quick_given[m_bound] = 1;
    for (int i = 0; i < Engine::kQuickSlots; ++i) {
        if (m_engine.quick_slot(i) == 0) {
            m_engine.set_quick_slot(i, kProxyId);
            m_quick_weapon[i] = m_bound;
            ++m_quick_rev;
            logf("quick select: %s put in slot %d", registry.def(m_bound)->id.c_str(), i);
            return;
        }
    }
}

bool ProxyBackend::on_game_equip(Registry& registry, int id) {
    if (!m_enabled || id != kProxyId) return true;
    const int sel = m_engine.wheel_selection();
    Handle h = kNoWeapon;
    if (sel >= 0 && sel < Engine::kQuickSlots && m_engine.quick_slot(sel) == kProxyId) h = m_quick_weapon[sel];
    if (h == kNoWeapon) h = m_bound;
    logf("game equips %d (wheel slot %d): %s", kProxyId, sel, h != kNoWeapon ? registry.def(h)->id.c_str() : "nothing bound");
    if (h == kNoWeapon || !registry.state(h)->owned || !registry.state(h)->available) {
        logf("game equip of %d refused: no custom weapon to show", kProxyId);
        return false;
    }
    if (m_engine.hand() == kProxyId) {
        if (h == m_bound && m_bound_look == registry.presentation(h)) return true;
        request_hand(registry, h);  // another custom weapon: through the wrench
        return false;
    }
    if (h != m_bound || m_bound_look != registry.presentation(h)) prepare_row(registry, h);
    registry.set_active(kNoWeapon);  // the tick sees the proxy enter and makes h active
    m_want = kNoWeapon;
    m_restore = kNoWeapon;
    m_phase = Phase::Idle;
    return true;
}

void ProxyBackend::after_game_save(Registry& registry) {
    if (!m_enabled || !m_in_save) return;
    m_in_save = false;
    m_engine.set_owned(kProxyId, m_saved_owned);
    m_engine.set_ammo(kProxyId, m_saved_ammo);
    if (m_saved_hand_slot == kProxyId) m_engine.set_equip_slot(0, kProxyId);
    for (int i = 0; i < Engine::kQuickSlots; ++i) {
        if (m_saved_quick & (1u << i)) m_engine.set_quick_slot(i, kProxyId);
    }
    m_saved_quick = 0;
    if (m_saved_last_held) m_engine.set_last_held(kProxyId);
    m_saved_last_held = false;
    sync_ammo(registry);
}

}  // namespace orw::rac2

namespace orw::rac2 {

Handle ProxyBackend::wheel_names(const Registry& registry, bool open, int hover, bool hide_name) {
    (void)open;
    if (!m_enabled || m_engine.level() < 0 || !m_engine.row_ready(kProxyId)) return kNoWeapon;
    // 0.44.0: the icons' colour is no longer zeroed here while the wheel is open; the mod's
    // Item_Colors hook colours each custom slot by its own weapon's look version instead.
    const int s = hover;
    const Handle h = s >= 0 && s < 8 && m_engine.quick_slot(s) == kProxyId ? m_quick_weapon[s] : kNoWeapon;
    const auto name = static_cast<std::uint16_t>(m_engine.row_u32(kProxyId, record::kName) & 0xFFFFu);
    if (h != kNoWeapon && m_bound != kNoWeapon && !hide_name) {
        // 0.48.0: the game writes the name itself (the mod answers Text_ById for it).
        if (m_name_blank && name == kNoName) m_engine.set_row_u16(kProxyId, record::kName, m_name_saved);
        m_name_blank = false;
        return h;
    }
    if (h != kNoWeapon && m_bound != kNoWeapon) {
        if (name != kNoName) {  // first time, or the row was prepared again since
            m_name_saved = name;
            m_engine.set_row_u16(kProxyId, record::kName, kNoName);
            if (!m_name_blank) logf("wheel over slot %d (%s): the game's name hidden", s, registry.def(h)->id.c_str());
            m_name_blank = true;
        }
        return h;
    }
    if (m_name_blank) {
        if (name == kNoName) m_engine.set_row_u16(kProxyId, record::kName, m_name_saved);
        m_name_blank = false;
    }
    return kNoWeapon;
}

bool ProxyBackend::bind_for_menu(const Registry& registry, Handle h) {
    if (!m_enabled || !registry.valid(h) || m_engine.level() < 0 || !m_engine.row_ready(kProxyId)) return false;
    if (m_bound != kNoWeapon) return true;
    if (m_phase != Phase::Idle || m_engine.hand() == kProxyId) return lend_row(registry, h);
    prepare_row(registry, h);
    m_menu_bound = true;
    logf("%s bound so the pause menu's page 2 shows", registry.def(h)->id.c_str());
    return true;
}

// The row is filled but nothing is bound, so the switch or restore under way goes on as before. The
// held class stays the row's own: it is what the game has in hand.
bool ProxyBackend::lend_row(const Registry& registry, Handle h) {
    if (!m_lent_row.empty()) return true;
    std::vector<std::uint32_t> was(kRecordSize / 4);
    for (std::size_t i = 0; i < was.size(); ++i)
        was[i] = m_engine.row_u32(kProxyId, static_cast<std::uint32_t>(4 * i));
    m_lent_owned = m_engine.owned(kProxyId);
    m_lent_loads = m_engine.loads();
    m_engine.copy_table_row(look_row(registry.presentation(h)), kProxyId);
    m_engine.set_row_u32(kProxyId, record::kExists, was[record::kExists / 4]);
    m_engine.set_row_u32(kProxyId, record::kClass, was[record::kClass / 4]);
    m_engine.set_row_u16(kProxyId, record::kNext, 0);
    m_engine.set_row_u16(kProxyId, record::kPrev, 0);
    m_engine.set_owned(kProxyId, true);
    m_lent_row = std::move(was);
    logf("row %d filled for the pause menu's page 2 (hand %d, nothing bound yet)", kProxyId, m_engine.hand());
    return true;
}

void ProxyBackend::unbind_menu() {
    if (!m_lent_row.empty()) {
        // A level load since has written the row again: nothing to put back.
        if (m_engine.loads() == m_lent_loads && m_engine.level() >= 0) {
            for (std::size_t i = 0; i < m_lent_row.size(); ++i)
                m_engine.set_row_u32(kProxyId, static_cast<std::uint32_t>(4 * i), m_lent_row[i]);
            m_engine.set_owned(kProxyId, m_lent_owned);
        }
        m_lent_row.clear();
        return;
    }
    if (!m_menu_bound) return;
    m_menu_bound = false;
    if (m_bound == kNoWeapon || m_phase != Phase::Idle || m_engine.hand() == kProxyId) return;
    unbind();
}

Result ProxyBackend::set_slot_weapon(const Registry& registry, int slot, Handle h) {
    if (!m_enabled || !m_quick_on) return Result::NotAvailable;
    if (slot < 0 || slot >= Engine::kQuickSlots) return Result::Unknown;
    if (h == kNoWeapon) {
        m_quick_weapon[slot] = kNoWeapon;
        return Result::Ok;
    }
    if (!registry.valid(h)) return Result::Unknown;
    if (!registry.state(h)->owned) return Result::NotOwned;
    if (!registry.state(h)->available) return Result::NotAvailable;
    if (m_engine.level() < 0 || !m_engine.row_ready(kProxyId)) return Result::NotAvailable;
    if (m_quick_weapon[slot] != h) {
        m_quick_weapon[slot] = h;
        if (!m_slot_set_logged) {
            m_slot_set_logged = true;
            logf("quick select: slot %d set to %s by another mod (logged once)", slot, registry.def(h)->id.c_str());
        }
    }
    if (m_quick_given.size() <= h) m_quick_given.resize(h + 1, 0);
    m_quick_given[h] = 1;
    // 33 is owned (drawn) only while something is bound: as after a load.
    if (m_bound == kNoWeapon && m_phase == Phase::Idle && m_engine.hand() != kProxyId) {
        logf("quick select: %s bound so another mod's slot shows", registry.def(h)->id.c_str());
        prepare_row(registry, h);
    }
    return Result::Ok;
}

Result ProxyBackend::assign_quick(Registry& registry, int slot, Handle h) {
    if (!m_enabled || !m_quick_on) return Result::NotAvailable;
    if (slot < 0 || slot >= Engine::kQuickSlots || !registry.valid(h)) return Result::Unknown;
    if (!registry.state(h)->owned) return Result::NotOwned;
    if (!registry.state(h)->available) return Result::NotAvailable;
    if (m_engine.level() < 0 || !m_engine.row_ready(kProxyId)) return Result::NotAvailable;
    // 33 must be owned for the ring to draw it (and for the game to keep it): bind h's row when
    // nothing is bound, as after a load.
    if (m_bound == kNoWeapon && m_phase == Phase::Idle && m_engine.hand() != kProxyId) prepare_row(registry, h);
    for (int i = 0; i < Engine::kQuickSlots; ++i) {
        if (i == slot || m_quick_weapon[i] != h) continue;
        m_quick_weapon[i] = kNoWeapon;
        m_engine.set_quick_entry(i, 0, 0);
        if (!m_quick_claimed && m_engine.quick_slot(i) == kProxyId) m_engine.set_quick_slot(i, 0);
        logf("quick select editor: %s moved from slot %d", registry.def(h)->id.c_str(), i);
    }
    m_quick_weapon[slot] = h;
    const bool ring = m_engine.set_quick_entry(slot, kProxyId, icon_of(registry, h));
    // 0.53.0: under a claim the ring may show another page; the claimant copies it into the slots.
    if (!m_quick_claimed) m_engine.set_quick_slot(slot, kProxyId);
    if (m_quick_given.size() <= h) m_quick_given.resize(h + 1, 0);
    m_quick_given[h] = 1;
    ++m_quick_rev;
    logf("quick select editor: %s put in slot %d%s", registry.def(h)->id.c_str(), slot, ring ? "" : " (ring not found)");
    return Result::Ok;
}

int ProxyBackend::look_class(const Registry& registry, Handle h) const {
    if (!ready() || !registry.valid(h)) return 0;
    const int row = look_row(registry.presentation(h));
    if (row <= 0 || row >= kRecordRows) return 0;
    return static_cast<int>(m_engine.table_u32(row, record::kClass));
}

int ProxyBackend::look_version(const Registry& registry, Handle h) const {
    if (!ready() || !registry.valid(h)) return 0;
    const int row = look_row(registry.presentation(h));
    if (row <= 0 || row >= kRecordRows) return 0;
    const std::uint32_t word = m_engine.table_u32(row, record::kVersion & ~3u);
    return static_cast<int>((word >> (8 * (record::kVersion & 3u))) & 0xFFu);
}

}  // namespace orw::rac2
