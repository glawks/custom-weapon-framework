// The RaC2 backend: shows custom weapons through one borrowed native item id (Approach A,
// docs/05-phase3-plan.md).
//
// Every custom weapon shares the proxy id. The weapon bound to it decides what the proxy's record
// row holds (a copy of a stock weapon's row, its "presentation"), and the backend keeps the
// proxy's ammo equal to that weapon's own ammo in the registry. To change which custom weapon is
// bound while the proxy is in hand, the backend puts the wrench in hand first, so the game makes
// the held weapon again from the new row.
//
// Engine-free: everything native goes through Engine, so this is unit-tested on the host.
#pragma once

#include "backend/rac2/engine.hpp"
#include "core/backend.hpp"
#include "core/registry.hpp"

#include <array>
#include <functional>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace orw::rac2 {

class ProxyBackend final : public Backend {
public:
    // The verified borrowed id and the item the switch passes through.
    static constexpr int kProxyId = 33;
    static constexpr int kWrenchId = 10;
    // Ticks a switch step may take before it is given up.
    static constexpr int kStepTimeoutTicks = 90;
    // Ticks after a level starts before the weapon that was in hand is put back.
    static constexpr int kRestoreDelayTicks = 30;
    // 0.18.0: a weapon put back after a level start (or a load) is tried again this often, so a
    // long intro cutscene no longer loses it.
    static constexpr int kRestoreRetryTicks = 60;
    static constexpr int kRestoreTries = 10;

    // `enabled`: whether this disc's proxy id is verified (false on discs not probed yet: the
    // backend then does nothing and ready() is false).
    ProxyBackend(Engine& engine, bool enabled, const char* name);

    // A presentation is a stock weapon's item id in the low byte and, above it, how many versions
    // on from its first row the look is (look(42, 3): the Gravity Bomb's fourth row). Past the end
    // of the item's chain the last row is used.
    static constexpr std::uint32_t look(int item, int versions = 0) {
        return static_cast<std::uint32_t>(item) | (static_cast<std::uint32_t>(versions) << 8);
    }
    static constexpr int look_item(std::uint32_t presentation) { return static_cast<int>(presentation & 0xFF); }
    static constexpr int look_versions(std::uint32_t presentation) { return static_cast<int>(presentation >> 8); }
    static constexpr int kMaxVersions = 8;

    // Whether `presentation` is a stock weapon this backend can show (30 Lancer, 42 Gravity Bomb:
    // both are given at every level start, so their classes are always loaded), at most
    // kMaxVersions on.
    static bool valid_presentation(std::uint32_t presentation);
    // Whether every level's presentation of `def` is one (the mod checks before registering).
    static bool valid_presentations(const WeaponDef& def);

    // ---- Backend ----
    const char* name() const override { return m_name; }
    bool ready() const override;
    Result request_hand(Registry& registry, Handle h) override;
    Handle in_hand() const override;
    void tick(Registry& registry) override;
    void before_game_save(Registry& registry) override;
    void after_game_save(Registry& registry) override;

    // ---- what the mod's hooks ask ----

    // Weapon_TakeAmmo, before the original: a shot of the proxy is a shot of the bound weapon.
    // `item` is as the game passes it (-1: the one in hand).
    void before_take_ammo(Registry& registry, int item);
    // Weapon_TakeAmmo, after the original: put the bound weapon's ammo back over the game's.
    void after_take_ammo(Registry& registry, int item);
    // Weapon_LevelUp: whether to block the step. The proxy never levels up. (The presentation's
    // real weapon is no longer blocked: after_record_death gives back what a custom weapon's
    // kill added to it, at once, so it only levels from its own kills.)
    bool block_level_up(const Registry& registry, int item) const;

    // Moby_RecordDeath, around the original: a kill's experience goes to the custom weapon that
    // made it (docs/07-phase4-plan.md, "Kill credit"). before_ notes the experience of the proxy
    // and of each look item; after_ gives each gain to its custom weapon and puts the game's
    // value back, or leaves it where the real weapon made the kill.
    // `moby` is the dying moby (0 unknown): its damage record is logged when a custom weapon is
    // bound and no watched item gained (0.5.4 diagnostics).
    // `victim_slot` is the dying moby's slot (-1 unknown), to find the custom weapon whose hit
    // (note_hit) killed it.
    void before_record_death(std::uint32_t moby = 0, int victim_slot = -1);
    void after_record_death(Registry& registry);

    // 0.58.0: a weapon mod posted a hit of custom weapon `weapon` on the moby in `victim_slot`
    // (service post_hit / post_hit_ex). The game credits the hit to the item in hand now; when
    // that enemy dies within kHitCreditTicks, the gain on that item goes to `weapon`, even after a
    // switch to another weapon.
    void note_hit(Handle weapon, int victim_slot);
    // 0.58.0: `weapon` fired (its mod's shot, or the game's shot of the proxy). A kill on the proxy
    // with no shot or hit to follow goes to the custom weapon that fired last (within the grace),
    // not to the one in hand.
    void note_fired(Handle weapon);

    // on_weapon_fire / on_shot_end: the shots in flight and whose they are. `key` is the shot's
    // serial (or its slot where it has none); a shot with no moby (flag ROUNDS) is not kept.
    void shot_fired(const Registry& registry, int item, std::uint32_t key, bool has_moby);
    void shot_ended(const Registry& registry, std::uint32_t key, int item, int reason);

    // Phase 4c, a weapon with kFlagCustomFire: whether `h` is the one in hand now (bound, the
    // proxy in hand, no switch running), the shot its mod fires (ammo and cooldown through the
    // registry, the game's count kept in step), and where its model was drawn last.
    bool in_hand(Handle h) const;
    Result custom_shot(Registry& registry, Handle h);
    bool model_frame(Handle h, float out[16]) const;
    bool model_animate(Handle h, int clip, float seconds, bool loop);

    // How many shots are being followed (for the test UI and tests).
    std::size_t shots_in_flight() const;
    // on_pad: whether to hold the fire button up (the proxy is in hand and its weapon cannot fire).
    bool fire_blocked(const Registry& registry) const;

    // Level_Load ran (a new level, or the same one again after a death): the rows were loaded
    // again, so the next tick treats it as a level start.
    void level_loaded() { m_level = -100; }

    // A save was loaded or a new game started: forget the binding (the game's bytes are new).
    void reset();

    // For logs and the test UI.
    Handle bound() const { return m_bound; }
    int hand_item() const { return ready() ? m_engine.hand() : 0; }  // 0.52.8: the raw item in hand
    // Whether the bound weapon's own model is in the hand now (phase 4b).
    bool showing_model() const { return m_prop_shown; }
    // The offset matrix (column-major) for a definition's model fields, at a level.
    static void model_matrix(const WeaponDef& def, float out[16], std::size_t level = 1);
    bool switching() const { return m_phase != Phase::Idle; }

    // Phase 5, step 1: while a custom weapon is bound (and the setting is on), the proxy id sits in
    // one quick select slot (the first empty one), so the wheel puts the bound weapon in hand. It
    // is taken out whenever nothing is bound (the proxy's own row is a cut weapon with no code)
    // and around every save. Called each tick after tick().
    // Step 2: each slot holding the proxy remembers its own weapon (m_quick_weapon). A weapon put
    // in hand that has no slot yet takes the first empty one.
    void set_quick_select(bool on) { m_quick_on = on; }
    // settled: the player is in control (not in a menu, a load or a level change).
    void sync_quick_select(Registry& registry, bool settled = true);
    // Phase 5 step 4b: a weapon's own installed icon for this level (0: its look's).
    void set_icon(const Registry& registry, Handle h, std::uint32_t icon);
    std::uint32_t icon_of(const Registry& registry, Handle h) const;
    // The game's Item_Equip, called by the game itself (quick select, the weapons menu), before the
    // original: for the proxy, binds the weapon of the slot the wheel closed on first. Returns
    // false when the original must not run (the backend switches itself, or nothing can be bound:
    // the proxy's own row is a cut weapon with no code).
    bool on_game_equip(Registry& registry, int id);
    // Step 2b: the slots' weapons by id ("" none), for the mod's save data, and putting them back
    // after a save loads (applied at the first tick in a level; only into empty slots, for owned
    // weapons). quick_revision() changes whenever an assignment does.
    std::array<std::string, 8> quick_ids(const Registry& registry) const;
    void restore_quick(const std::array<std::string, 8>& ids);
    std::uint32_t quick_revision() const { return m_quick_rev; }
    // 0.19.0: while the wheel is open over a slot holding the proxy, the game would write the
    // bound weapon's name (row 33's) for it. The row's name is set to a text id the game does not
    // have (kNoName) so it writes none, and the slot's own weapon is returned for the overlay to
    // name; anything else puts the row's name back. Called each tick.
    static constexpr std::uint16_t kNoName = 0xFFFF;
    // `hover`: the slot the open wheel points at (-1: closed or none).
    // (0.20.0 zeroed row 33's version byte while the wheel was open; 0.44.0 colours each custom
    // slot by its own weapon instead, in the mod's Item_Colors hook.)
    Handle wheel_names(const Registry& registry, bool open, int hover, bool hide_name = true);
    // 0.21.0 (5c): the Quick Select editor's page 2 put `h` in ring slot `slot`: the slot holds
    // the proxy for h, and any other slot that held h is emptied (as the game moves an item that
    // is already on the ring). Works on the editor's ring (the wheel cache) and on the slots, so
    // it holds whether or not the game copies the ring back when the editor closes.
    Result assign_quick(Registry& registry, int slot, Handle h);
    // 0.52.7: with nothing bound, row 33 is unowned and the pause grids draw its cells empty: bind h
    // (as after a load) so page 2 shows. True if bound now.
    // 0.63.1: with 33 in hand and nothing bound (a save loaded with a custom weapon in hand, paused
    // before it was put back) or a switch under way, the row is only filled, and put back after.
    bool bind_for_menu(const Registry& registry, Handle h);
    // The weapon on its way to the hand (a switch, or waiting to be put back after a level start).
    Handle pending() const { return m_want != kNoWeapon ? m_want : m_restore; }
    // And unbound again when page 2 closes, unless it was equipped since (no quick select slot given).
    void unbind_menu();
    // 0.26.0 (vendor): the held class of h's look (the vendor's preview model), 0 when unknown;
    // and row 33's words, for the vendor to show each custom entry's icon and texts.
    int look_class(const Registry& registry, Handle h) const;
    // 0.27.1: the version byte (+0x04, the icon's colour) of h's look row, 0 when unknown.
    int look_version(const Registry& registry, Handle h) const;
    // 0.36.0: any item's row word and ammo, for the Weapons page 2 highlight fix.
    std::uint32_t item_row_u32(int id, std::uint32_t offset) const { return ready() ? m_engine.row_u32(id, offset) : 0; }
    std::int32_t item_ammo(int id) const { return ready() ? m_engine.ammo(id) : 0; }
    void set_item_ammo(int id, std::int32_t ammo) { if (ready()) m_engine.set_ammo(id, ammo); }
    void set_item_row_u32(int id, std::uint32_t offset, std::uint32_t value) { if (ready()) m_engine.set_row_u32(id, offset, value); }
    std::uint32_t proxy_row_u32(std::uint32_t offset) const { return ready() ? m_engine.row_u32(kProxyId, offset) : 0; }
    void set_proxy_row_u32(std::uint32_t offset, std::uint32_t value) {
        if (ready()) m_engine.set_row_u32(kProxyId, offset, value);
    }
    // 0.27.0 (vendor ammo): row 33's ammo, and a pause of the ammo sync while the vendor shows
    // another weapon's ammo through it. Resuming rewrites the bound weapon's cap and ammo.
    std::int32_t proxy_ammo() const { return ready() ? m_engine.ammo(kProxyId) : 0; }
    // 0.45.0: row 33's XP word (xp[33]), for a ring or wheel slot's XP bar while it is drawn.
    std::int32_t proxy_xp() const { return ready() ? m_engine.xp(kProxyId) : 0; }
    void set_proxy_xp(std::int32_t xp) {
        if (ready()) m_engine.set_xp(kProxyId, xp);
    }
    void set_proxy_ammo(std::int32_t ammo) {
        if (ready()) m_engine.set_ammo(kProxyId, ammo);
        m_ammo_written = -1;
    }
    void pause_ammo_sync(bool paused) {
        if (m_ammo_paused && !paused) m_bound_cap = -1;
        m_ammo_paused = paused;
        m_ammo_written = -1;
    }
    // 0.55.1 (docs/27): rounds the game itself added to ammo[33] since the last sync (an ammo
    // pickup from a crate) go to the bound weapon. Call at the start of a tick, before tick().
    // Returns the rounds credited (0 none).
    std::int32_t credit_game_ammo(Registry& registry);
    // 0.56.0 (docs/27 step 2): which weapon a rise in ammo[33] is for when a crate pickup made for
    // a custom weapon was just collected (kNoWeapon: none, the bound weapon's as before; *amount
    // gets the pickup's rounds). Set by the mod's pickup tracker; asked only when ammo[33] rose,
    // again for what is left while it answers a weapon.
    void set_pickup_target(std::function<Handle(std::int32_t*)> fn) { m_pickup_target = std::move(fn); }
    // A word of weapon h's look row in the record table (the row its proxy row is copied from).
    std::uint32_t look_row_u32(const Registry& registry, Handle h, std::uint32_t offset) const {
        return ready() && registry.valid(h) ? m_engine.table_u32(look_row(registry.presentation(h)), offset) : 0;
    }
    // 0.55.3: log up to n lines about ammo[33] changes the framework did not make.
    void set_ammo_debug(int n) { m_ammo_debug = n; }
    Handle quick_weapon(int slot) const { return slot >= 0 && slot < 8 ? m_quick_weapon[slot] : kNoWeapon; }
    // 0.53.0 (B1, the service's set_slot_weapon): another mod (a wheel with more pages, EQS) put
    // the proxy for h in quick select slot `slot` (h kNoWeapon: no custom weapon there). Only the
    // map changes: the caller writes the slot and the wheel's cache itself. With nothing bound, h
    // is bound (row only) so the wheel draws it. Quiet: a wheel may call it every pad report.
    Result set_slot_weapon(const Registry& registry, int slot, Handle h);
    // While claimed, that mod places custom weapons: the framework gives a newly bound weapon no
    // slot by itself, the editor's page 2 writes only the ring (the claimant copies it into the
    // slots), and a wheel close on the slot it closed on last time counts (another page's slot).
    void set_quick_claimed(bool on) { m_quick_claimed = on; }
    bool quick_claimed() const { return m_quick_claimed; }
    // The slot holding the proxy, or -1.
    int quick_slot_of_proxy() const;

private:
    enum class Phase { Idle, Unholster, Equip };

    struct Shot {
        std::uint32_t key;
        int item;          // the item the shot reported (33, or the look's real item)
        int credits;       // the item whose experience its kills raise (the look's real item:
                           // PAL run 1, a bomb reported as 33 credits 42)
        Handle weapon;     // the custom weapon that fired it; kNoWeapon: the real weapon
        long fired;        // tick
        long ended;        // tick it ended, -1 while it flies
    };
    // A shot's kill may come a while after the shot ends: the game records a death when the
    // enemy's death animation ends, not at the hit (NTSC-U run 1: a bomb's kill came after the
    // 45 ticks 0.4.1 allowed). 5 seconds; a later shot of the real weapon still wins.
    static constexpr long kShotGraceTicks = 300;
    // A hit noted by note_hit: whose, on which moby, which item the game credits for it.
    struct HitNote {
        int victim;        // moby slot
        Handle weapon;
        int credit_item;   // the item in hand when it was posted
        long tick;
    };
    // 10 seconds: the longest seen from hit to recorded death was about 156 ticks.
    static constexpr long kHitCreditTicks = 600;
    static constexpr std::size_t kMaxHitNotes = 128;
    static constexpr std::size_t kMaxShots = 64;
    // The items whose experience a kill can raise for a custom weapon.
    static constexpr std::array<int, 3> kWatchedXp = {kProxyId, 30, 42};

    // Who earned experience gained on `item`: a custom weapon, or kNoWeapon for the real weapon.
    Handle earner(int item) const;
    // Shows or takes away the bound weapon's own model (each tick).
    void update_model(const Registry& registry, int hand);
    void drop_model();
    // The table row the presentation shows.
    int look_row(std::uint32_t presentation) const;
    void prepare_row(const Registry& registry, Handle h);
    void sync_ammo(const Registry& registry);
    void start_equip(Registry& registry);
    void fail(Registry& registry, const char* why);
    void unbind();
    void logf(const char* fmt, ...);
    int resolve(int item) const;

    Engine& m_engine;
    bool m_enabled;
    const char* m_name;

    Handle m_bound = kNoWeapon;      // whose presentation the proxy row holds
    Handle m_want = kNoWeapon;       // what a pending switch puts in hand
    Phase m_phase = Phase::Idle;
    int m_wait = 0;
    int m_level = -100;
    int m_restore_in = 0;            // ticks until a weapon is put back after a level start
    Handle m_restore = kNoWeapon;
    Handle m_restoring = kNoWeapon;  // the restore under way (tried again if the switch fails)
    int m_restore_tries = 0;
    bool m_settled = true;           // the player is in control (sync_quick_select's settled)
    int m_last_hand = -1;
    std::uint32_t m_bound_look = 0;  // the presentation the row was made from
    int m_bound_row = -1;
    std::int32_t m_bound_cap = -1;   // the ammo capacity written in the row

    // The model in the hand (phase 4b).
    std::uint32_t m_prop_loads = 0xFFFFFFFFu;
    int m_prop = -1;                 // the prop of this load, for m_prop_model
    std::string m_prop_model;
    std::map<std::string, int> m_props;  // every one made this load, by model
    bool m_prop_failed = false;      // prop_create refused this model in this load: not again
    bool m_prop_shown = false;
    std::uint32_t m_prop_on = 0;     // the held moby it was attached to
    Handle m_prop_for = kNoWeapon;   // whose offset it was attached with
    float m_prop_offset[16] = {};
    int m_attach_wait = 0;           // ticks before a refused attach is tried again
    bool m_attach_refused = false;    // the offset it was attached with (a change re-attaches)

    // Kill credit.
    long m_tick = 0;
    std::vector<Shot> m_shots;
    std::array<std::int32_t, kWatchedXp.size()> m_xp_before{};
    static constexpr int kItems = 56;
    std::array<std::int32_t, kItems> m_all_xp_before{};
    int m_death_item = -1;
    int m_death_attacker = -1;
    int m_death_slot = -1;
    std::vector<HitNote> m_hit_notes;
    Handle m_last_fired = kNoWeapon;
    long m_last_fired_tick = 0;
    bool m_in_death = false;

    // What the save hook took away from the proxy's bytes.
    bool m_saved_owned = false;
    bool m_menu_bound = false;  // 0.52.7: bound only for page 2
    bool lend_row(const Registry& registry, Handle h);
    std::vector<std::uint32_t> m_lent_row;  // 0.63.1: row 33 as it was before page 2 filled it (empty: not filled)
    bool m_lent_owned = false;
    std::uint32_t m_lent_loads = 0;
    std::int32_t m_saved_ammo = 0;
    int m_saved_hand_slot = 0;
    bool m_saved_last_held = false;
    unsigned m_saved_quick = 0;      // bit per quick select slot the save hook emptied

    bool m_quick_on = false;
    void follow_wheel(Registry& registry);
    void act_on_wheel(Registry& registry, int sel, Handle h);
    int m_wheel_pending = -2, m_wheel_wait = 0, m_stamp_used = -2;
    Handle m_wheel_pending_h = kNoWeapon;     // 0.53.0: the slot's weapon when the wheel closed
    std::array<Handle, 8> m_prev_quick{};     // 0.53.0: the slots' weapons at the last tick
    bool m_quick_claimed = false;             // 0.53.0: another mod places custom weapons
    bool m_slot_set_logged = false;
    void show_icons(const Registry& registry);
    bool m_icon_logged = false;
    struct OwnIcon {
        std::uint32_t icon = 0;
        std::uint32_t loads = 0;
    };
    std::vector<OwnIcon> m_own_icons;  // by handle
    std::array<Handle, 8> m_quick_weapon{};  // per quick select slot: its custom weapon
    std::uint32_t m_quick_rev = 0;
    bool m_name_blank = false;
    std::uint16_t m_name_saved = 0;
    bool m_quick_restore = false;
    std::array<std::string, 8> m_quick_restore_ids{};
    int m_wheel_last = -2;                    // the wheel selection seen last tick
    std::vector<char> m_quick_given;          // by handle: given a slot by itself already
    bool m_in_save = false;
    int m_ammo_debug = 0;
    std::function<Handle(std::int32_t*)> m_pickup_target;  // 0.56.0
    std::int32_t m_ammo_written = -1;     // 0.55.1: ammo[33] as sync_ammo last left it (-1 unknown)
    Handle m_ammo_written_for = kNoWeapon; // and for which weapon
    bool m_ammo_paused = false;  // 0.27.0: the vendor shows another weapon's ammo in row 33
};

}  // namespace orw::rac2
