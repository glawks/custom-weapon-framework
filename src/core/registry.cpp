#include "core/registry.hpp"
#include "core/page_groups.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace orw {

const char* to_string(Result r) {
    switch (r) {
    case Result::Ok: return "ok";
    case Result::InvalidId: return "invalid id";
    case Result::InvalidField: return "invalid field";
    case Result::Taken: return "id taken";
    case Result::Closed: return "registration closed";
    case Result::Unknown: return "unknown weapon";
    case Result::NotOwned: return "not owned";
    case Result::NotAvailable: return "not available";
    case Result::Cooldown: return "cooling down";
    case Result::NoAmmo: return "no ammo";
    case Result::BadData: return "bad saved data";
    }
    return "?";
}

namespace {

constexpr std::size_t kMaxId = 63;
constexpr std::size_t kMaxName = 40;
constexpr std::size_t kMaxDescription = 240;
constexpr std::size_t kMaxIcon = 128;
constexpr std::size_t kMaxModId = 63;
constexpr float kMaxCooldown = 60.0f;

bool printable(std::string_view s) {
    return std::all_of(s.begin(), s.end(), [](char c) { return c >= 0x20 && c <= 0x7E; });
}

bool id_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '/';
}

// ---- little-endian byte writer and reader for save() / load() ----

void put_u8(std::vector<std::uint8_t>& b, std::uint8_t v) { b.push_back(v); }
void put_u16(std::vector<std::uint8_t>& b, std::uint16_t v) {
    b.push_back(static_cast<std::uint8_t>(v));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
}
void put_u32(std::vector<std::uint8_t>& b, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void put_str(std::vector<std::uint8_t>& b, const std::string& s) {
    put_u8(b, static_cast<std::uint8_t>(s.size()));
    b.insert(b.end(), s.begin(), s.end());
}

struct Reader {
    const std::vector<std::uint8_t>& b;
    std::size_t at = 0;
    bool ok = true;
    bool need(std::size_t n) {
        if (!ok || at > b.size() || b.size() - at < n) ok = false;
        return ok;
    }
    std::uint8_t u8() { return need(1) ? b[at++] : 0; }
    std::uint16_t u16() {
        if (!need(2)) return 0;
        const std::uint16_t v = static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8));
        at += 2;
        return v;
    }
    std::uint32_t u32() {
        if (!need(4)) return 0;
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(b[at + i]) << (8 * i);
        at += 4;
        return v;
    }
    std::string str() {
        const std::size_t n = u8();
        if (!need(n)) return {};
        std::string s(reinterpret_cast<const char*>(b.data() + at), n);
        at += n;
        return s;
    }
};

constexpr std::uint8_t kMagic[4] = {'O', 'R', 'W', 'S'};
constexpr std::uint16_t kFormat = 2;
constexpr std::uint8_t kSavedOwned = 1u << 0;
constexpr std::uint8_t kSavedAvailable = 1u << 1;
// A record's payload in format 1: u8 flags, s32 ammo. Format 2 appends u32 xp (the level is
// recomputed from it). Later formats may append; readers skip it.
constexpr std::uint16_t kPayload1 = 5;
constexpr std::uint16_t kPayload2 = 9;
constexpr float kMaxXpScale = 100.0f;

}  // namespace

// ---- validation ----

bool Registry::valid_mod_id(std::string_view mod) {
    if (mod.empty() || mod.size() > kMaxModId) return false;
    for (char c : mod) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')) {
            return false;
        }
    }
    return true;
}

Result Registry::validate(std::string_view caller_mod, const WeaponDef& d) {
    if (!valid_mod_id(caller_mod)) return Result::InvalidId;
    const std::string_view id = d.id;
    if (id.empty() || id.size() > kMaxId || !std::all_of(id.begin(), id.end(), id_char)) {
        return Result::InvalidId;
    }
    const std::size_t slash = id.find('/');
    if (slash == std::string_view::npos || id.substr(0, slash) != caller_mod || slash + 1 == id.size()
        || id.back() == '/' || id.find("//") != std::string_view::npos) {
        return Result::InvalidId;
    }
    if (d.name.empty() || d.name.size() > kMaxName || !printable(d.name)) return Result::InvalidField;
    if (d.description.size() > kMaxDescription || !printable(d.description)) return Result::InvalidField;
    if (d.icon.size() > kMaxIcon || !printable(d.icon)) return Result::InvalidField;
    if (d.max_ammo < 0 || d.starting_ammo < 0 || d.ammo_per_shot < 0) return Result::InvalidField;
    if (d.max_ammo > 0 && d.starting_ammo > d.max_ammo) return Result::InvalidField;
    if (d.max_ammo > 0 && d.ammo_per_shot > d.max_ammo) return Result::InvalidField;
    if (!std::isfinite(d.cooldown_seconds) || d.cooldown_seconds < 0.0f || d.cooldown_seconds > kMaxCooldown) {
        return Result::InvalidField;
    }
    if (d.flags & ~(kFlagStartsOwned | kFlagDryFire | kFlagCustomFire)) return Result::InvalidField;
    // Experience.
    const std::size_t levels = d.level_xp.size() + 1;
    if (levels > kMaxLevels) return Result::InvalidField;
    for (std::size_t i = 0; i < d.level_xp.size(); ++i) {
        if (d.level_xp[i] == 0 || (i > 0 && d.level_xp[i] <= d.level_xp[i - 1])) return Result::InvalidField;
    }
    if (!d.level_max_ammo.empty()) {
        if (d.level_max_ammo.size() != levels || d.max_ammo == 0) return Result::InvalidField;
        for (std::int32_t m : d.level_max_ammo) {
            if (m <= 0 || d.ammo_per_shot > m) return Result::InvalidField;
        }
        if (d.starting_ammo > d.level_max_ammo[0]) return Result::InvalidField;
    }
    if (d.level_presentation.size() > levels) return Result::InvalidField;
    if (!std::isfinite(d.xp_scale) || d.xp_scale < 0.0f || d.xp_scale > kMaxXpScale) return Result::InvalidField;
    if (d.ammo_price < 0 || (d.ammo_price > 0 && d.max_ammo == 0)) return Result::InvalidField;
    if (d.level_name.size() > levels) return Result::InvalidField;
    for (const std::string& n : d.level_name) {
        if (n.size() > kMaxName || !printable(n)) return Result::InvalidField;
    }
    if (!valid_page_group(d.page_group)) return Result::InvalidField;
    // Model.
    const auto good_model = [](std::string_view m) {
        return m.empty() || (m.size() <= kMaxIcon && printable(m) && m.size() >= 5 && m.substr(m.size() - 4) == ".glb" &&
                             m.front() != '/' && m.find("..") == std::string_view::npos &&
                             m.find('\\') == std::string_view::npos);
    };
    const auto good_scale = [](float s) { return std::isfinite(s) && s > 0.0f && s <= 100.0f; };
    if (!good_model(d.model) || !good_scale(d.model_scale)) return Result::InvalidField;
    if (d.level_model.size() > levels || d.level_model_scale.size() > levels) return Result::InvalidField;
    for (const std::string& m : d.level_model) {
        if (!good_model(m)) return Result::InvalidField;
    }
    for (std::size_t i = 0; i < d.level_model_scale.size(); ++i) {
        if (!good_scale(d.level_model_scale[i]) || !good_scale(d.model_scale_at(i + 1))) return Result::InvalidField;
    }
    for (int i = 0; i < 3; ++i) {
        if (!std::isfinite(d.model_offset[i]) || std::fabs(d.model_offset[i]) > 10.0f) return Result::InvalidField;
        if (!std::isfinite(d.model_rotation[i]) || std::fabs(d.model_rotation[i]) > 360.0f) return Result::InvalidField;
    }
    return Result::Ok;
}

// ---- registration ----

Result Registry::register_weapon(std::string_view caller_mod, const WeaponDef& def, Handle* out) {
    if (out) *out = kNoWeapon;
    if (m_closed) return Result::Closed;
    const Result v = validate(caller_mod, def);
    if (v != Result::Ok) return v;
    if (find(def.id) != kNoWeapon) return Result::Taken;

    Entry e;
    e.def = def;
    e.owner_mod = std::string(caller_mod);
    e.state = fresh_state(def);
    m_weapons.push_back(std::move(e));
    const Handle h = static_cast<Handle>(m_weapons.size());
    rebuild_sorted();
    if (out) *out = h;
    emit(Event::Registered, h);
    return Result::Ok;
}

void Registry::close() {
    if (m_closed) return;
    m_closed = true;
    emit(Event::Closed, kNoWeapon);
}

// ---- lookup ----

Handle Registry::find(std::string_view id) const {
    for (std::size_t i = 0; i < m_weapons.size(); ++i) {
        if (m_weapons[i].def.id == id) return static_cast<Handle>(i + 1);
    }
    return kNoWeapon;
}

Registry::Entry* Registry::entry(Handle h) { return valid(h) ? &m_weapons[h - 1] : nullptr; }
const Registry::Entry* Registry::entry(Handle h) const { return valid(h) ? &m_weapons[h - 1] : nullptr; }

const WeaponDef* Registry::def(Handle h) const {
    const Entry* e = entry(h);
    return e ? &e->def : nullptr;
}

const WeaponState* Registry::state(Handle h) const {
    const Entry* e = entry(h);
    return e ? &e->state : nullptr;
}

std::vector<std::string_view> Registry::page_groups() const {
    std::vector<std::string_view> groups;
    for (const Entry& e : m_weapons) groups.push_back(e.def.page_group);
    return groups;
}

const std::string& Registry::owner_mod(Handle h) const {
    static const std::string none;
    const Entry* e = entry(h);
    return e ? e->owner_mod : none;
}

void Registry::rebuild_sorted() {
    m_sorted.clear();
    for (std::size_t i = 0; i < m_weapons.size(); ++i) m_sorted.push_back(static_cast<Handle>(i + 1));
    std::sort(m_sorted.begin(), m_sorted.end(),
              [this](Handle a, Handle b) { return m_weapons[a - 1].def.id < m_weapons[b - 1].def.id; });
}

std::uint64_t Registry::layout_hash() const {
    // FNV-1a over the fields that must agree between machines.
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&h](const void* p, std::size_t n) {
        const auto* c = static_cast<const std::uint8_t*>(p);
        for (std::size_t i = 0; i < n; ++i) {
            h ^= c[i];
            h *= 1099511628211ull;
        }
    };
    for (Handle s : m_sorted) {
        const WeaponDef& d = m_weapons[s - 1].def;
        mix(d.id.data(), d.id.size());
        mix("\0", 1);
        const std::int32_t ints[3] = {d.max_ammo, d.ammo_per_shot, static_cast<std::int32_t>(d.flags)};
        mix(ints, sizeof ints);
        mix(&d.cooldown_seconds, sizeof d.cooldown_seconds);
        for (std::uint32_t x : d.level_xp) mix(&x, sizeof x);
        mix("\1", 1);
        for (std::int32_t m : d.level_max_ammo) mix(&m, sizeof m);
        mix("\2", 1);
    }
    return h;
}

// ---- state ----

std::uint8_t Registry::level_for(const WeaponDef& def, std::uint32_t xp) {
    std::uint8_t level = 1;
    for (std::uint32_t step : def.level_xp) {
        if (xp < step) break;
        ++level;
    }
    return level;
}

std::int32_t Registry::cap(const Entry& e) {
    if (e.def.level_max_ammo.empty()) return e.def.max_ammo;
    const std::size_t i = std::min<std::size_t>(e.state.level, e.def.level_max_ammo.size()) - 1;
    return e.def.level_max_ammo[i];
}

std::int32_t Registry::max_ammo(Handle h) const {
    const Entry* e = entry(h);
    return e ? cap(*e) : 0;
}

const std::string& Registry::name(Handle h) const {
    static const std::string none;
    const Entry* e = entry(h);
    return e ? e->def.name_at(e->state.level) : none;
}

std::uint32_t Registry::level_count(Handle h) const {
    const Entry* e = entry(h);
    return e ? 1 + static_cast<std::uint32_t>(e->def.level_xp.size()) : 0;
}

std::string Registry::name_with_level(Handle h) const {
    const Entry* e = entry(h);
    if (!e) return {};
    const std::size_t level = e->state.level;
    const std::string& shown = e->def.name_at(level);
    const bool own = level >= 1 && level <= e->def.level_name.size() && !e->def.level_name[level - 1].empty();
    if (own || e->def.level_xp.empty()) return shown;
    const std::string both = shown + " V" + std::to_string(level);
    return both.size() <= kMaxName ? both : shown;
}

std::uint32_t Registry::presentation(Handle h) const {
    const Entry* e = entry(h);
    if (!e) return 0;
    const std::size_t i = e->state.level - 1u;
    if (i < e->def.level_presentation.size() && e->def.level_presentation[i] != 0) {
        return e->def.level_presentation[i];
    }
    return e->def.presentation;
}

void Registry::level_progress(Handle h, std::uint32_t* into, std::uint32_t* span) const {
    std::uint32_t a = 0, b = 0;
    if (const Entry* e = entry(h)) {
        const std::size_t level = e->state.level;
        const std::uint32_t base = level >= 2 ? e->def.level_xp[level - 2] : 0;
        if (level - 1 < e->def.level_xp.size()) {
            b = e->def.level_xp[level - 1] - base;
            a = std::min(e->state.xp - base, b);
        }
    }
    if (into) *into = a;
    if (span) *span = b;
}

Result Registry::add_xp(Handle h, std::uint32_t amount, std::uint32_t* levels) {
    if (levels) *levels = 0;
    Entry* e = entry(h);
    if (!e) return Result::Unknown;
    if (!e->state.owned) return Result::NotOwned;
    if (amount == 0) return Result::Ok;
    const std::uint32_t xp = e->state.xp > UINT32_MAX - amount ? UINT32_MAX : e->state.xp + amount;
    if (xp == e->state.xp) return Result::Ok;
    e->state.xp = xp;
    const std::uint8_t old_level = e->state.level;
    e->state.level = level_for(e->def, xp);
    emit(Event::Experience, h);
    if (e->state.level > old_level) {
        if (levels) *levels = e->state.level - old_level;
        if (cap(*e) > 0) e->state.ammo = cap(*e);  // as the game's level-up: a full weapon
        emit(Event::LevelUp, h);
    }
    return Result::Ok;
}

Result Registry::buy_ammo(Handle h, std::int32_t bolts, std::int32_t* rounds, std::int32_t* cost) {
    if (rounds) *rounds = 0;
    if (cost) *cost = 0;
    Entry* e = entry(h);
    if (!e) return Result::Unknown;
    if (!e->state.owned) return Result::NotOwned;
    if (e->def.ammo_price <= 0 || cap(*e) == 0) return Result::InvalidField;
    const std::int32_t room = cap(*e) - e->state.ammo;
    if (room <= 0) return Result::Ok;
    const std::int32_t n = std::min(room, std::max(bolts, 0) / e->def.ammo_price);
    if (n <= 0) return Result::NoAmmo;
    e->state.ammo += n;
    if (rounds) *rounds = n;
    if (cost) *cost = n * e->def.ammo_price;
    emit(Event::Ammo, h);
    return Result::Ok;
}

WeaponState Registry::fresh_state(const WeaponDef& def) const {
    WeaponState s;
    s.owned = (def.flags & kFlagStartsOwned) != 0;
    s.ammo = s.owned ? def.starting_ammo : 0;
    return s;
}

Result Registry::grant(Handle h) {
    Entry* e = entry(h);
    if (!e) return Result::Unknown;
    if (e->state.owned) return Result::Ok;  // as Item_Give: owning again keeps the ammo
    e->state.owned = true;
    if (e->state.ammo == 0) e->state.ammo = e->def.starting_ammo;
    emit(Event::Owned, h);
    return Result::Ok;
}

Result Registry::revoke(Handle h) {
    Entry* e = entry(h);
    if (!e) return Result::Unknown;
    if (!e->state.owned) return Result::Ok;
    if (m_active == h) {
        m_active = kNoWeapon;
        emit(Event::Activated, kNoWeapon);
    }
    e->state.owned = false;
    emit(Event::Revoked, h);
    return Result::Ok;
}

Result Registry::set_available(Handle h, bool available) {
    Entry* e = entry(h);
    if (!e) return Result::Unknown;
    if (e->state.available == available) return Result::Ok;
    e->state.available = available;
    emit(Event::Availability, h);
    return Result::Ok;
}

Result Registry::set_ammo(Handle h, std::int32_t ammo) {
    Entry* e = entry(h);
    if (!e) return Result::Unknown;
    if (cap(*e) == 0) return Result::Ok;  // endless
    const std::int32_t v = std::clamp(ammo, 0, cap(*e));
    if (v == e->state.ammo) return Result::Ok;
    e->state.ammo = v;
    emit(Event::Ammo, h);
    return Result::Ok;
}

Result Registry::add_ammo(Handle h, std::int32_t delta, std::int32_t* leftover) {
    if (leftover) *leftover = 0;
    Entry* e = entry(h);
    if (!e) return Result::Unknown;
    if (cap(*e) == 0) return Result::Ok;
    const std::int64_t want = static_cast<std::int64_t>(e->state.ammo) + delta;
    const std::int64_t got = std::clamp<std::int64_t>(want, 0, cap(*e));
    if (leftover) *leftover = static_cast<std::int32_t>(want - got);
    if (got != e->state.ammo) {
        e->state.ammo = static_cast<std::int32_t>(got);
        emit(Event::Ammo, h);
    }
    return Result::Ok;
}

Result Registry::can_fire(Handle h) const {
    const Entry* e = entry(h);
    if (!e) return Result::Unknown;
    if (!e->state.owned) return Result::NotOwned;
    if (!e->state.available) return Result::NotAvailable;
    if (e->state.cooldown_remaining > 0.0f) return Result::Cooldown;
    if (e->def.max_ammo > 0 && e->state.ammo < e->def.ammo_per_shot) return Result::NoAmmo;
    return Result::Ok;
}

Result Registry::fire(Handle h) {
    const Result r = can_fire(h);
    if (r != Result::Ok) return r;
    Entry* e = entry(h);
    if (e->def.max_ammo > 0) e->state.ammo -= e->def.ammo_per_shot;
    e->state.cooldown_remaining = e->def.cooldown_seconds;
    ++e->state.shots;
    emit(Event::Fired, h);
    return Result::Ok;
}

Result Registry::set_model_placement(Handle h, float scale, const float offset[3], const float rotation[3]) {
    Entry* e = entry(h);
    if (!e) return Result::Unknown;
    WeaponDef d = e->def;
    d.model_scale = scale;
    for (int i = 0; i < 3; ++i) {
        d.model_offset[i] = offset[i];
        d.model_rotation[i] = rotation[i];
    }
    const Result r = validate(e->owner_mod, d);
    if (r != Result::Ok) return r;
    e->def = std::move(d);
    return Result::Ok;
}

void Registry::tick(float seconds) {
    if (!(seconds > 0.0f)) return;
    // Cooldowns run for every weapon, in hand or not: each keeps its own timer.
    for (Entry& e : m_weapons) {
        if (e.state.cooldown_remaining > 0.0f) {
            e.state.cooldown_remaining = std::max(0.0f, e.state.cooldown_remaining - seconds);
        }
    }
}

// ---- active weapon ----

Result Registry::set_active(Handle h) {
    if (h == kNoWeapon) {
        if (m_active != kNoWeapon) {
            m_active = kNoWeapon;
            emit(Event::Activated, kNoWeapon);
        }
        return Result::Ok;
    }
    const Entry* e = entry(h);
    if (!e) return Result::Unknown;
    if (!e->state.owned) return Result::NotOwned;
    if (!e->state.available) return Result::NotAvailable;
    if (e->def.max_ammo > 0 && e->state.ammo < e->def.ammo_per_shot && !(e->def.flags & kFlagDryFire)) {
        return Result::NoAmmo;
    }
    if (m_active == h) return Result::Ok;
    m_active = h;
    emit(Event::Activated, h);
    return Result::Ok;
}

// ---- observers ----

int Registry::observe(Observer fn) {
    const int id = m_next_observer++;
    m_observers.emplace_back(id, std::move(fn));
    return id;
}

void Registry::unobserve(int id) {
    m_observers.erase(std::remove_if(m_observers.begin(), m_observers.end(),
                                     [id](const auto& o) { return o.first == id; }),
                      m_observers.end());
}

void Registry::emit(Event e, Handle h) {
    ++m_revision;
    // A copy: an observer may observe or unobserve while being called.
    const auto observers = m_observers;
    for (const auto& o : observers) o.second(e, h);
}

// ---- persistence ----

std::vector<std::uint8_t> Registry::save() const {
    std::vector<std::uint8_t> b(std::begin(kMagic), std::end(kMagic));
    put_u16(b, kFormat);
    put_u16(b, 0);
    const Entry* active = entry(m_active);
    put_str(b, active ? active->def.id : std::string());
    put_u32(b, static_cast<std::uint32_t>(m_weapons.size() + m_dormant.size()));
    auto record = [&b](const std::string& id, const WeaponState& s) {
        put_str(b, id);
        put_u16(b, kPayload2);
        put_u8(b, static_cast<std::uint8_t>((s.owned ? kSavedOwned : 0) | (s.available ? kSavedAvailable : 0)));
        put_u32(b, static_cast<std::uint32_t>(s.ammo));
        put_u32(b, s.xp);
    };
    for (Handle h : m_sorted) record(m_weapons[h - 1].def.id, m_weapons[h - 1].state);
    for (const Dormant& d : m_dormant) record(d.id, d.state);
    return b;
}

Result Registry::load(const std::vector<std::uint8_t>& bytes) {
    Reader r{bytes};
    if (bytes.size() < 4 || std::memcmp(bytes.data(), kMagic, 4) != 0) return Result::BadData;
    r.at = 4;
    const std::uint16_t format = r.u16();
    r.u16();
    if (!r.ok || format == 0) return Result::BadData;
    const std::string active_id = r.str();
    const std::uint32_t count = r.u32();
    if (!r.ok || count > 100000) return Result::BadData;

    std::vector<std::pair<std::string, WeaponState>> records;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::string id = r.str();
        const std::uint16_t payload = r.u16();
        if (!r.ok || payload < kPayload1 || !r.need(payload)) return Result::BadData;
        const std::size_t end = r.at + payload;
        WeaponState s;
        const std::uint8_t flags = r.u8();
        s.owned = (flags & kSavedOwned) != 0;
        s.available = (flags & kSavedAvailable) != 0;
        s.ammo = static_cast<std::int32_t>(r.u32());
        if (payload >= kPayload2) s.xp = r.u32();
        r.at = end;  // fields of later formats are skipped
        if (!r.ok) return Result::BadData;
        records.emplace_back(std::move(id), s);
    }

    // Everything read: now replace the state.
    for (Entry& e : m_weapons) e.state = fresh_state(e.def);
    m_dormant.clear();
    for (auto& [id, s] : records) {
        if (Entry* e = entry(find(id))) {
            e->state.owned = s.owned;
            e->state.available = s.available;
            e->state.xp = s.xp;
            e->state.level = level_for(e->def, s.xp);
            e->state.ammo = cap(*e) > 0 ? std::clamp(s.ammo, 0, cap(*e)) : 0;
        } else {
            m_dormant.push_back({id, s});
        }
    }
    const Handle a = find(active_id);
    const Entry* ae = entry(a);
    m_active = (ae && ae->state.owned && ae->state.available) ? a : kNoWeapon;
    emit(Event::Loaded, kNoWeapon);
    emit(Event::Activated, m_active);
    return Result::Ok;
}

void Registry::reset() {
    for (Entry& e : m_weapons) e.state = fresh_state(e.def);
    m_dormant.clear();
    m_active = kNoWeapon;
    emit(Event::Loaded, kNoWeapon);
    emit(Event::Activated, kNoWeapon);
}

}  // namespace orw
