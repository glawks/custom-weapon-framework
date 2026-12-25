// The custom weapon registry: registration, lookup, per-weapon state and the active weapon.
//
// Engine-free and single-threaded (the game's thread). A backend observes it (Event) and drives
// the engine; UIs read it and call set_active. See docs/03-phase2-registry.md.
#pragma once

#include "core/weapon.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace orw {

// What changed, for observers.
enum class Event {
    Registered,     // a weapon was added (only before close)
    Closed,         // registration closed: the weapon list is final for the session
    Owned,          // granted
    Revoked,        // taken away
    Availability,   // available changed
    Ammo,           // ammo changed
    Fired,          // a shot was taken (ammo and cooldown already updated)
    Activated,      // became the active weapon (handle), or none (kNoWeapon)
    Experience,     // xp changed (a level-up comes as Experience then LevelUp)
    LevelUp,        // the level rose (ammo already filled to the new cap)
    Loaded,         // state replaced from saved data
};

class Registry {
public:
    using Observer = std::function<void(Event, Handle)>;

    // ---- registration (open until close()) ----

    // Validates `def` for the mod `caller_mod` and adds it. On Ok, *out (if given) gets its handle.
    Result register_weapon(std::string_view caller_mod, const WeaponDef& def, Handle* out = nullptr);
    // Ends registration (OpenRAC's on_mods_loaded). Later registrations return Closed.
    void close();
    bool closed() const { return m_closed; }

    // ---- lookup ----

    std::size_t size() const { return m_weapons.size(); }
    // The handle of string id `id`, or kNoWeapon.
    Handle find(std::string_view id) const;
    bool valid(Handle h) const { return h != kNoWeapon && h <= m_weapons.size(); }
    // Null for an invalid handle.
    const WeaponDef* def(Handle h) const;
    const WeaponState* state(Handle h) const;
    // 0.68.0: every weapon's page group, by handle (index handle - 1), for pages_by_group.
    std::vector<std::string_view> page_groups() const;
    // Which mod registered the weapon ("" for an invalid handle).
    const std::string& owner_mod(Handle h) const;
    // Every handle in string-id order: the same order on every machine with the same mods, for
    // network indices and the party hash. Stable once closed.
    const std::vector<Handle>& sorted() const { return m_sorted; }
    // A hash of (id, max ammo, ammo per shot, cooldown, flags) in sorted order, for party rules.
    std::uint64_t layout_hash() const;

    // ---- state ----

    Result grant(Handle h);                 // owned, with starting ammo the first time
    Result revoke(Handle h);                // not owned; deactivates it if active
    Result set_available(Handle h, bool available);
    Result set_ammo(Handle h, std::int32_t ammo);               // clamped to 0..max
    // Adds `delta` (may be negative), clamped; *leftover gets what did not fit (positive) or
    // could not be taken (negative).
    Result add_ammo(Handle h, std::int32_t delta, std::int32_t* leftover = nullptr);
    // Whether the weapon could fire now: owned, available, cooled down, enough ammo.
    Result can_fire(Handle h) const;
    // Takes one shot: checks can_fire, spends ammo_per_shot, starts the cooldown.
    Result fire(Handle h);
    // The weapon's max ammo at its current level (0: endless).
    std::int32_t max_ammo(Handle h) const;
    // The presentation for the weapon's current level.
    std::uint32_t presentation(Handle h) const;
    // Its name at its current level. Valid as long as the weapon is registered; "" for none.
    const std::string& name(Handle h) const;
    // 0.63.0: the name with its level behind it ("Blaster V3"), for the game's menus. Just the name
    // for a weapon with one level, at a level with a name of its own (that already tells them
    // apart, as the game's do), or when the two would be longer than a name may be.
    std::string name_with_level(Handle h) const;
    // How many levels it has (1: it doesn't level up), 0 for no weapon.
    std::uint32_t level_count(Handle h) const;
    // XP from the current level to the next: *into, *span (span 0 at the last level).
    void level_progress(Handle h, std::uint32_t* into, std::uint32_t* span) const;
    // Adds `amount` XP (saturating). Each level reached fills the ammo to the new cap.
    // *levels (if given) gets how many levels were gained. Needs the weapon owned.
    Result add_xp(Handle h, std::uint32_t amount, std::uint32_t* levels = nullptr);
    // Buys rounds to fill the weapon with up to `bolts` bolts at its ammo_price: *rounds and
    // *cost (if given) get what was bought and what it cost (the caller takes the bolts).
    // InvalidField: the weapon has no price or is endless. NoAmmo: not even one round affordable
    // (or already full: *rounds 0, Ok).
    Result buy_ammo(Handle h, std::int32_t bolts, std::int32_t* rounds = nullptr, std::int32_t* cost = nullptr);
    // Moves a weapon's model in the hand (a tuning setting): the definition's model_scale,
    // model_offset and model_rotation, validated as at registration. The only change a
    // definition takes after registration; not saved.
    Result set_model_placement(Handle h, float scale, const float offset[3], const float rotation[3]);
    // Advances every weapon's cooldown by `seconds` (one game tick).
    void tick(float seconds);

    // ---- the active weapon ----

    Handle active() const { return m_active; }
    // Makes `h` active (kNoWeapon: none). A weapon must be owned and available; with no ammo it
    // must allow dry fire. Selecting the active weapon again is Ok and changes nothing.
    Result set_active(Handle h);

    // ---- change tracking ----

    // Grows on every change; a UI can compare it each frame.
    std::uint64_t revision() const { return m_revision; }
    // Returns an id for unobserve. Observers run in the order they were added, after the change.
    int observe(Observer fn);
    void unobserve(int id);

    // ---- persistence (the mod's save sidecar) ----

    // Every weapon's saved state by string id, plus records of weapons not registered this
    // session (kept as they were, so removing and reinstalling a weapon mod loses nothing).
    std::vector<std::uint8_t> save() const;
    // Replaces the state from save(); weapons with no record get a new game's state. BadData
    // leaves the state as it was.
    Result load(const std::vector<std::uint8_t>& bytes);
    // A new game: every weapon to its starting state, dormant records dropped.
    void reset();

    // Validation, exposed for tests and for a mod that wants to check before registering.
    static bool valid_mod_id(std::string_view mod);
    static Result validate(std::string_view caller_mod, const WeaponDef& def);

private:
    struct Entry {
        WeaponDef def;
        WeaponState state;
        std::string owner_mod;
    };
    struct Dormant {
        std::string id;
        WeaponState state;
    };

    Entry* entry(Handle h);
    const Entry* entry(Handle h) const;
    WeaponState fresh_state(const WeaponDef& def) const;
    static std::int32_t cap(const Entry& e);
    static std::uint8_t level_for(const WeaponDef& def, std::uint32_t xp);
    void emit(Event e, Handle h);
    void rebuild_sorted();

    std::vector<Entry> m_weapons;   // index = handle - 1
    std::vector<Handle> m_sorted;
    std::vector<Dormant> m_dormant;
    std::vector<std::pair<int, Observer>> m_observers;
    int m_next_observer = 1;
    Handle m_active = kNoWeapon;
    std::uint64_t m_revision = 0;
    bool m_closed = false;
};

}  // namespace orw
