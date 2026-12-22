// Custom weapons in the vendor's own list (docs/19, 0.26.0). NTSC-U v1.01.
// SPDX-License-Identifier: GPL-3.0-or-later
//
// From the 0.25.0 hook probe: the vendor's state (relocated 0x21F240) holds 64 entries of 0x18
// bytes at +0x140 {item, kind (1 ammo), class (the preview model), price text (3291), marked,
// upgrade}, the count at +0x740 and the cursor at +0x80. Vendor_BuildList fills them (as the vendor
// opens and after each purchase), Vendor_Price gives the cursor entry's price, the name and the
// description come from Text_ById (the row's name id and its description id), and Vendor_DrawList
// asks Item_VersionColor once per icon, for the entries cursor-5 .. cursor+6 that exist, in order.
//
// So each custom weapon for sale is added as an entry of item 33 (the proxy) with its look's class.
// While an entry of ours is under the cursor its price, name and description are ours (the text
// through the port's text slots, 0x7F10 on). While the list is drawn, row 33's icon is set to each
// of our entries' own as its colour is asked, and put back after. The game's purchase gives item 33
// through Item_Give, which is caught: the framework grants the weapon instead.
//
// 0.27.0, ammo (docs/19 step 2): each owned custom weapon with an ammo price gets a kind 1 entry of
// item 33 after the game's last ammo entry. The game's ammo dialog reads the price per round
// (+0x88 u16) and the cap (+0x8E u16) from row 33 and the rounds held from ammo[33], so while such an
// entry is under the cursor those are that weapon's (the backend's ammo sync paused). After a
// purchase the game rebuilds the list; the rise in ammo[33] is then credited to the weapon. Leaving
// the entry or the vendor puts row 33 and ammo[33] back.
#pragma once
#include <openrac/mod.hpp>

#include "core/registry.hpp"
#include "backend/rac2/proxy_backend.hpp"
#include "backend/rac2/discs.hpp"

#include <algorithm>
#include <cmath>
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <set>
#include <string>

namespace vendor_native {

constexpr int kProxy = orw::rac2::ProxyBackend::kProxyId;
constexpr std::int32_t kTextSlot = 0x7F10;

struct Vendor {
    using TextById = std::int32_t (*)(std::int32_t);
    std::function<void(const std::string&)> log;
    std::set<std::int32_t> asked_logged;  // 0.52.1 diagnostics
    unsigned slot_logged = 0;
    std::array<orw::Handle, 64> entry{};  // our weapon at each entry, 0 for the game's
    bool drawing = false;
    int draw_index = 0;       // the next entry whose colour is asked
    int draw_first = 0;
    bool icon_changed = false;
    std::uint32_t icon_saved = 0;
    std::uint32_t version_saved = 0;  // row 33's word at +0x04 (the version byte, the icon's colour)
    char name_open = 0, name_close = 0;  // the colour codes around a description's name
    TextById text_fn = nullptr;
    bool text_tried = false;

    static bool valid(std::uint32_t a) { return a >= 0x100000 && a < 0x1FFFF00; }
    static std::uint32_t state(openrac::Mod& mod) { return mod.relocate(orw::rac2::ui().vendor_state); }
    static bool open(openrac::Mod& mod) {
        const std::uint32_t mode = mod.relocate(orw::rac2::ui().game_mode);
        return valid(mode) && mod.memory().read<std::int32_t>(mode) == 5;
    }

    // Ours under the cursor, else 0; `kind` (0 the weapon, 1 its ammo) when given.
    orw::Handle at_cursor(openrac::Mod& mod, std::int32_t* kind = nullptr) const {
        const std::uint32_t v = state(mod);
        if (!valid(v) || !open(mod)) return orw::kNoWeapon;
        const int c = mod.memory().read<std::int32_t>(v + 0x80);
        if (c < 0 || c >= 64 || c >= mod.memory().read<std::int32_t>(v + 0x740)) return orw::kNoWeapon;
        const std::uint32_t e = v + 0x140u + 0x18u * static_cast<std::uint32_t>(c);
        if (mod.memory().read<std::int32_t>(e) != kProxy) return orw::kNoWeapon;
        if (kind) *kind = mod.memory().read<std::int32_t>(e + 4);
        return entry[c];
    }
    // 0.43.0: our entries the vendor shows now (cursor-5 .. cursor+6), for the icon slots.
    void visible(openrac::Mod& mod, std::vector<orw::Handle>& out) const {
        const std::uint32_t v = state(mod);
        if (!valid(v) || !open(mod)) return;
        const int c = mod.memory().read<std::int32_t>(v + 0x80), n = mod.memory().read<std::int32_t>(v + 0x740);
        for (int i = std::max(0, c - 5); i <= c + 6 && i < n && i < 64; ++i)
            if (entry[static_cast<std::size_t>(i)] != orw::kNoWeapon) out.push_back(entry[static_cast<std::size_t>(i)]);
    }
    // Ours under the cursor when it is a weapon (kind 0) entry.
    orw::Handle weapon_at_cursor(openrac::Mod& mod) const {
        std::int32_t kind = -1;
        const orw::Handle h = at_cursor(mod, &kind);
        return kind == 0 ? h : orw::kNoWeapon;
    }

    // ---- 0.27.0: ammo ----
    orw::Handle shown = orw::kNoWeapon;  // the weapon whose ammo row 33 shows now
    std::uint32_t saved_88 = 0, saved_8c = 0;
    std::int32_t saved_ammo = 0, shown_ammo = 0;

    static bool sells_ammo(const orw::Registry& registry, orw::Handle h) {
        return registry.state(h)->owned && registry.def(h)->ammo_price > 0 && registry.max_ammo(h) > 0;
    }
    void show_ammo(orw::Registry& registry, orw::rac2::ProxyBackend& backend, orw::Handle h) {
        saved_88 = backend.proxy_row_u32(0x88);
        saved_8c = backend.proxy_row_u32(0x8C);
        saved_ammo = backend.proxy_ammo();
        backend.pause_ammo_sync(true);
        const auto price = static_cast<std::uint32_t>(std::clamp<std::int32_t>(registry.def(h)->ammo_price, 1, 0xFFFF));
        const auto cap = static_cast<std::uint32_t>(std::clamp<std::int32_t>(registry.max_ammo(h), 1, 0xFFFF));
        backend.set_proxy_row_u32(0x88, (saved_88 & 0xFFFF0000u) | price);  // +0x88 price per round
        backend.set_proxy_row_u32(0x8C, (saved_8c & 0x0000FFFFu) | (cap << 16));  // +0x8E cap
        shown_ammo = registry.state(h)->ammo;
        backend.set_proxy_ammo(shown_ammo);
        shown = h;
    }
    void hide_ammo(orw::rac2::ProxyBackend& backend) {
        if (shown == orw::kNoWeapon) return;
        backend.set_proxy_row_u32(0x88, saved_88);
        backend.set_proxy_row_u32(0x8C, saved_8c);
        backend.set_proxy_ammo(saved_ammo);
        backend.pause_ammo_sync(false);  // the next sync writes the bound weapon's cap and ammo
        shown = orw::kNoWeapon;
    }
    // Rounds the game added to ammo[33] since it was shown go to the weapon.
    void credit_ammo(orw::Registry& registry, orw::rac2::ProxyBackend& backend) {
        if (shown == orw::kNoWeapon) return;
        const std::int32_t now = backend.proxy_ammo();
        if (now == shown_ammo) return;
        const auto r = registry.set_ammo(shown, now);
        log("vendor: ammo for " + registry.def(shown)->id + ": " + std::to_string(shown_ammo) + " -> " +
            std::to_string(now) + " (" + orw::to_string(r) + ")");
        shown_ammo = now;
    }
    // ---- 0.28.0: the weapon's own model in the preview ----
    int preview_class = -1;       // the class whose menu pictures we draw with our model, -1 none
    orw::Handle preview_for = orw::kNoWeapon;
    float preview_tune = 1.0f;    // setting vendor_model_scale
    // 0.30.0: the middle of a stock class's own mesh (its .glb as the port draws it), in model
    // space, and (0.31.0) out[3] its size (box diagonal); false when not found. Set by main.cpp.
    std::function<bool(int cls, float out[4])> native_centre;
    float preview_turn[3] = {0.0f, 0.0f, 0.0f};  // 0.28.1: settings vendor_model_turn_x/y/z (degrees)
    // 0.29.0: the point the vendor holds still while it spins the preview (see pivot()).
    float applied_tune[7] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    // The point (in the preview moby's model space) that the vendor keeps still while the model
    // spins. Each frame the vendor's preview update (level code L00_00374C18) turns the moby about
    // its own z, rebuilds its matrix (func_002A0F48, which also puts the world centre of the class's
    // bounding sphere for the current animation frame at moby +0x00, in 1/1024 units), then moves
    // the moby by (position - that centre) and rebuilds it: the sphere's centre stays on the pivot.
    // Our mesh only replaces what is drawn, so that sphere is still the borrowed class's: in model
    // space its centre is sphere.xyz / 1024 (func_002A0F48 scales it by the moby's scale, as the
    // vertices are). False until the vendor has bound its preview moby.
    static bool pivot(openrac::Mod& mod, float out[3]) {
        const auto mem = mod.memory();
        const std::uint32_t v = state(mod);
        if (!valid(v) || mem.read<std::int32_t>(v + 0x88) == 0) return false;  // modelActive
        const std::uint32_t moby = mem.read<std::uint32_t>(v + 0x2C);
        if (!valid(moby)) return false;
        const std::uint32_t cls = mem.read<std::uint32_t>(moby + 0x24);
        if (!valid(cls)) return false;
        const std::uint8_t frame = mem.read<std::uint8_t>(moby + 0x42);
        std::uint32_t sphere = moby + 0x80;  // the cached one (frame 255 is a blend the game keeps)
        if (frame != 255) {
            const std::uint32_t p = mem.read<std::uint32_t>(cls + 0x48 + 4u * frame);
            if (valid(p)) sphere = p;
        }
        for (int i = 0; i < 3; ++i) out[i] = mem.read<float>(sphere + 4u * static_cast<std::uint32_t>(i)) / 1024.0f;
        return true;
    }

    // 0.29.1: the preview's pose. BindVendorPreviewModel (L00_0037A2E8) takes the preview's place
    // (camera space), size (w) and first turn from g_preview_pose_table[entry item] (level data
    // L00_0028D900, 64 bytes an item: rotation, position, then the upgraded version's two, picked
    // by the item row's +0x04). Our entries are item 33, which has no pose of its own, so while one
    // is under the cursor row 33 holds the look's own pose (both halves the look's first), as a
    // stock entry of that weapon would get. Put back when the cursor leaves. (0.29.3: place and size
    // only, see below.)
    // 0.46.0: g_preview_pose_table (L00 0x0028D900 on NTSC-U v1.01) comes from discs.hpp, ui().pose_table.
    orw::Handle posed = orw::kNoWeapon;
    std::array<std::uint32_t, 16> pose_saved{};
    void pose(openrac::Mod& mod, const orw::Registry& registry, orw::Handle want) {
        if (want == posed) return;
        const auto mem = mod.memory();
        // A level-program global (D_L00_...): relocate_level, not relocate (0.29.1 read the wrong place).
        const std::uint32_t table = mod.relocate_level(0, orw::rac2::ui().pose_table);
        if (!valid(table)) return;
        const std::uint32_t row33 = table + 64u * static_cast<std::uint32_t>(kProxy);
        if (posed != orw::kNoWeapon)
            for (std::uint32_t i = 0; i < 16; ++i) mem.write<std::uint32_t>(row33 + 4 * i, pose_saved[i]);
        posed = want;
        if (want == orw::kNoWeapon) return;
        for (std::uint32_t i = 0; i < 16; ++i) pose_saved[i] = mem.read<std::uint32_t>(row33 + 4 * i);
        const int item = orw::rac2::ProxyBackend::look_item(registry.presentation(want));
        const std::uint32_t from = table + 64u * static_cast<std::uint32_t>(item);
        // 0.29.3: the look's place and size (+0x10, w = size) only. Its first turn (+0x00) is posed
        // for the look's own model (the Gravity Bomb's tilt turned our mesh at an odd angle); the
        // turn stays item 33's, which the weapon's own menu_model_rotation was tuned against.
        for (std::uint32_t half = 0; half < 2; ++half)
            for (std::uint32_t i = 4; i < 8; ++i) mem.write<std::uint32_t>(row33 + 32 * half + 4 * i, mem.read<std::uint32_t>(from + 4 * i));
        log("vendor: preview pose of item " + std::to_string(item) + " for " + registry.def(want)->id + " (place " +
            std::to_string(mem.read<float>(from + 16)) + " " + std::to_string(mem.read<float>(from + 20)) + " " +
            std::to_string(mem.read<float>(from + 24)) + ", size " + std::to_string(mem.read<float>(from + 28)) +
            "; item 33's own: place " + std::to_string(as_float(pose_saved[4])) + " " + std::to_string(as_float(pose_saved[5])) +
            " " + std::to_string(as_float(pose_saved[6])) + ", size " + std::to_string(as_float(pose_saved[7])) + ")");
    }
    static float as_float(std::uint32_t u) {
        float f;
        std::memcpy(&f, &u, 4);
        return f;
    }

    // 0.31.0: which way is up, in a moby's model space, for a preview turn. The vendor spins the
    // preview about world z and holds only the sphere centre's world x and y (L00_00374C18 moves
    // +0x10/+0x14, never +0x18), so a stock weapon's height is its own mesh as its pose turns it.
    // The model-space direction that ends up as world z is the third component of each axis row the
    // game's euler_rotation_basis (func_002833F0, NTSC v1.01) builds from a turn: rows at moby
    // +0xC0/+0xD0/+0xE0 (the images of model x, y, z). We let the game build them on the preview
    // moby itself and put its 64 bytes back at once, so its own convention is used and nothing
    // drawn changes. The spin (turn z) is left at 0: it does not change world z.
    using EulerBasis = void (*)(std::int32_t, std::int32_t);
    EulerBasis euler_fn = nullptr;
    bool euler_tried = false;
    bool up_of(openrac::Mod& mod, std::uint32_t moby, float rx, float ry, float u[3]) {
        if (!euler_tried) {
            euler_tried = true;
            euler_fn = mod.function<EulerBasis>(orw::rac2::ui().fn_euler_basis);
            log(euler_fn ? "vendor: euler_rotation_basis found" : "vendor: euler_rotation_basis not found (height = pivot)");
        }
        if (!euler_fn || !valid(moby)) return false;
        const auto mem = mod.memory();
        std::array<std::uint32_t, 16> saved{};
        for (std::uint32_t i = 0; i < 16; ++i) saved[i] = mem.read<std::uint32_t>(moby + 0xC0 + 4 * i);
        mem.write<float>(moby + 0xF0, rx);
        mem.write<float>(moby + 0xF4, ry);
        mem.write<float>(moby + 0xF8, 0.0f);
        euler_fn(static_cast<std::int32_t>(moby + 0xC0), static_cast<std::int32_t>(moby + 0xF0));
        for (std::uint32_t i = 0; i < 3; ++i) u[i] = mem.read<float>(moby + 0xC8 + 0x10 * i);
        for (std::uint32_t i = 0; i < 16; ++i) mem.write<std::uint32_t>(moby + 0xC0 + 4 * i, saved[i]);
        const float len = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
        if (!std::isfinite(len) || len < 0.5f) return false;
        for (int i = 0; i < 3; ++i) u[i] /= len;
        return true;
    }
    // Up for the preview as drawn (the live moby's turn) and for the look weapon's own first turn
    // in the pose table. Found once per weapon shown (the turns do not change while it is).
    orw::Handle up_for = orw::kNoWeapon;
    bool up_ok = false;
    float up_live[3] = {0, 0, 1}, up_look[3] = {0, 0, 1};
    float up_turn[2] = {0, 0};  // the live turn they were found for (found again if it changes)
    bool ups(openrac::Mod& mod, const orw::Registry& registry, orw::Handle want) {
        const auto mem = mod.memory();
        const std::uint32_t moby = mem.read<std::uint32_t>(state(mod) + 0x2C);
        const std::uint32_t table = mod.relocate_level(0, orw::rac2::ui().pose_table);
        if (!valid(moby) || !valid(table)) return false;
        const float mx = mem.read<float>(moby + 0xF0), my = mem.read<float>(moby + 0xF4);
        if (want == up_for && mx == up_turn[0] && my == up_turn[1]) return up_ok;
        up_for = want;
        up_turn[0] = mx, up_turn[1] = my;
        const int item = orw::rac2::ProxyBackend::look_item(registry.presentation(want));
        const std::uint32_t look = table + 64u * static_cast<std::uint32_t>(item);
        const float lx = mem.read<float>(look), ly = mem.read<float>(look + 4);
        up_ok = up_of(mod, moby, mx, my, up_live) && up_of(mod, moby, lx, ly, up_look);
        if (up_ok)
            log("vendor: up in model space: as drawn (turn " + std::to_string(mx) + " " + std::to_string(my) + ") " +
                std::to_string(up_live[0]) + " " + std::to_string(up_live[1]) + " " + std::to_string(up_live[2]) +
                "; item " + std::to_string(item) + "'s own (turn " + std::to_string(lx) + " " + std::to_string(ly) + ") " +
                std::to_string(up_look[0]) + " " + std::to_string(up_look[1]) + " " + std::to_string(up_look[2]));
        return up_ok;
    }

    void preview(openrac::Mod& mod, const orw::Registry& registry, const orw::rac2::ProxyBackend& backend) {
        orw::Handle want = weapon_at_cursor(mod);
        pose(mod, registry, want);
        if (want != orw::kNoWeapon && registry.def(want)->menu_model.empty()) want = orw::kNoWeapon;
        float pv[3] = {0.0f, 0.0f, 0.0f};
        if (want != orw::kNoWeapon && !pivot(mod, pv)) return;  // the preview model is not bound yet
        // 0.31.0: the height, separately from the pivot. The game holds only the sphere centre's
        // world x and y still; the height is the moby's place plus the mesh as its turn stands it
        // up. A stock weapon's visual middle sits at dot(up_look, its mesh middle) above the place
        // (its own turn from the pose table). Ours slides along the spin axis (up_live, so it
        // cannot orbit) from the pivot until its middle is as high: t = dot(up_look, middle) -
        // dot(up_live, pivot). (0.30.0 took the stock middle's model z as height, ignoring that the
        // look's own turn tilts its mesh: too low.) Size: the stock mesh's diagonal over ours, so
        // ours is as big as the look weapon's stock model in the same place.
        float native[4] = {0.0f, 0.0f, 0.0f, 0.0f};
        bool have_native = false, have_up = false;
        float lift = 0.0f;
        if (want != orw::kNoWeapon && native_centre) {
            const int cls = backend.look_class(registry, want);
            have_native = cls > 0 && native_centre(cls, native);
            have_up = have_native && ups(mod, registry, want);
            if (have_up) {
                lift = up_look[0] * native[0] + up_look[1] * native[1] + up_look[2] * native[2] -
                       (up_live[0] * pv[0] + up_live[1] * pv[1] + up_live[2] * pv[2]);
                for (int i = 0; i < 3; ++i) pv[i] += lift * up_live[i];
            }
        }
        if (want == orw::kNoWeapon) up_for = orw::kNoWeapon;
        const float tune[7] = {preview_tune, preview_turn[0], preview_turn[1], preview_turn[2], pv[0], pv[1], pv[2]};
        const bool retune = !std::equal(tune, tune + 7, applied_tune);
        if (want == preview_for && !(retune && want != orw::kNoWeapon)) return;
        std::copy(tune, tune + 7, applied_tune);
        if (preview_class >= 0) mod.moby_model_class(preview_class, OPENRAC_MODEL_MENU, -1);
        preview_class = -1;
        preview_for = want;
        if (want == orw::kNoWeapon) return;
        const orw::WeaponDef* d = registry.def(want);
        const int cls = backend.look_class(registry, want);
        const int model = mod.model_create(d->menu_model);
        if (cls <= 0 || model < 0) {
            log("vendor: no preview model for " + d->id + (model < 0 ? " (model_create refused " + d->menu_model + ")" : " (no class)"));
            return;
        }
        orw::WeaponDef m;
        // 0.31.0: fitted to the stock mesh when both sizes are known; the weapon's own
        // menu_model_scale is used only when they are not.
        const bool fitted = have_native && native[3] > 0.0f && d->menu_model_size > 0.0f;
        const float fit = fitted ? native[3] / d->menu_model_size : d->menu_model_scale;
        m.model_scale = fit * preview_tune;
        for (int i = 0; i < 3; ++i) {
            m.model_offset[i] = d->menu_model_offset[i] + pv[i];
            m.model_rotation[i] = d->menu_model_rotation[i] + preview_turn[i];
        }
        float matrix[16];
        orw::rac2::ProxyBackend::model_matrix(m, matrix);
        // 0.29.0: the mesh's middle (turned and scaled) goes on the class's bounding-sphere centre,
        // the point the vendor keeps still each frame, so it spins on the spot as a stock one does.
        const float* c = d->menu_model_centre;
        for (int r = 0; r < 3; ++r)
            matrix[12 + r] -= matrix[r] * c[0] + matrix[4 + r] * c[1] + matrix[8 + r] * c[2];
        const int r = mod.moby_model_class(cls, OPENRAC_MODEL_MENU, model, matrix);
        if (r == OPENRAC_HOOK_OK) preview_class = cls;
        log("vendor: preview of " + d->id + " drawn with " + d->menu_model + " on class " + std::to_string(cls) +
            " (place " + std::to_string(pv[0]) + " " + std::to_string(pv[1]) + " " + std::to_string(pv[2]) +
            (have_native ? ", stock mesh middle " + std::to_string(native[0]) + " " + std::to_string(native[1]) + " " +
                               std::to_string(native[2]) + " size " + std::to_string(native[3]) +
                               (have_up ? ", lift " + std::to_string(lift) : std::string(", up unknown (height = pivot)"))
                         : std::string(", stock mesh not found (height = pivot)")) +
            ", own size " + std::to_string(d->menu_model_size) +
            (fitted ? ", fitted scale " + std::to_string(fit) + " (weapon's own " + std::to_string(d->menu_model_scale) + " not used)"
                    : std::string(", weapon's own scale")) +
            ", centre " + std::to_string(d->menu_model_centre[0]) + " " + std::to_string(d->menu_model_centre[1]) + " " +
            std::to_string(d->menu_model_centre[2]) + ", scale " + std::to_string(m.model_scale) + ", turn " + std::to_string(m.model_rotation[0]) + " " +
            std::to_string(m.model_rotation[1]) + " " + std::to_string(m.model_rotation[2]) + ", offset " +
            std::to_string(m.model_offset[0]) + " " + std::to_string(m.model_offset[1]) + " " +
            std::to_string(m.model_offset[2]) + ")" +
            (r == OPENRAC_HOOK_OK ? "" : r == OPENRAC_HOOK_TAKEN ? ": taken by another mod" : ": refused"));
    }

    // Once a tick and before each draw: row 33 shows the ammo of the entry under the cursor.
    // 0.52.3: the purchase prompt names a weapon entry with GetLocalizedString(row +0x08) and the
    // top bar describes it with row +0x46 (decomp DrawVendorPurchasePrompt, PreviewInfo.text). On
    // PAL the look's row (the Lancer's) has 0 in both, so one answer went to both boxes. When the
    // two are the same, row 33 gets our own text slots' ids (slot 0 the name, slot 1 the
    // description) while our weapon entry is under the cursor, and its words back after (only if
    // the row still holds ours: a purchase prepares row 33 again).
    bool ids_swapped = false;
    std::uint32_t saved_08 = 0, saved_44 = 0;
    orw::Handle ids_for = orw::kNoWeapon;
    void tick_text_ids(openrac::Mod& mod, const orw::Registry& registry, orw::rac2::ProxyBackend& backend) {
        std::int32_t kind = -1;
        const orw::Handle h = at_cursor(mod, &kind);
        // 0.52.6: its ammo entry too (the prompt writes "<name> <Ammo>" from row +0x08).
        const bool want = h != orw::kNoWeapon && (kind == 0 || kind == 1) && registry.valid(h);
        if (ids_swapped && (!want || h != ids_for)) {
            if (backend.proxy_row_u32(0x08) == static_cast<std::uint32_t>(kTextSlot))
                backend.set_proxy_row_u32(0x08, saved_08);
            if ((backend.proxy_row_u32(0x44) >> 16) == static_cast<std::uint32_t>(kTextSlot + 1))
                backend.set_proxy_row_u32(0x44, saved_44);
            ids_swapped = false;
            ids_for = orw::kNoWeapon;
        }
        if (!want || ids_swapped) return;
        const std::uint32_t w08 = backend.proxy_row_u32(0x08), w44 = backend.proxy_row_u32(0x44);
        if (static_cast<std::int32_t>(w08) != static_cast<std::int16_t>(w44 >> 16)) return;  // ids differ: text() tells them apart
        const orw::WeaponDef* d = registry.def(h);
        const std::string& name = registry.name(h);
        if (slot_text(mod, 0, name) == 0) return;
        const std::string t = name_open ? std::string(1, name_open) + name + std::string(1, name_close) : name;
        if (slot_text(mod, 1, t + ": " + d->description) == 0) return;
        saved_08 = w08;
        saved_44 = w44;
        backend.set_proxy_row_u32(0x08, static_cast<std::uint32_t>(kTextSlot));
        backend.set_proxy_row_u32(0x44, (w44 & 0xFFFFu) | (static_cast<std::uint32_t>(kTextSlot + 1) << 16));
        ids_swapped = true;
        ids_for = h;
        if (log) log("vendor: " + d->id + "'s name and description ids are the same (" + std::to_string(w08) +
                     "): row 33 shows text slots 0 and 1 while it is under the cursor");
    }

    void update(openrac::Mod& mod, orw::Registry& registry, orw::rac2::ProxyBackend& backend) {
        tick_text_ids(mod, registry, backend);
        preview(mod, registry, backend);
        std::int32_t kind = -1;
        orw::Handle want = at_cursor(mod, &kind);
        if (kind != 1 || (want != orw::kNoWeapon && !sells_ammo(registry, want))) want = orw::kNoWeapon;
        if (want == shown) return;
        credit_ammo(registry, backend);
        hide_ammo(backend);
        if (want != orw::kNoWeapon) show_ammo(registry, backend, want);
    }

    // After the game's Vendor_BuildList: add each custom weapon for sale.
    // Before the game's Vendor_BuildList (it runs after each purchase): credit bought rounds.
    void before_build(orw::Registry& registry, orw::rac2::ProxyBackend& backend) { credit_ammo(registry, backend); }

    void build(openrac::Mod& mod, const orw::Registry& registry, const orw::rac2::ProxyBackend& backend) {
        entry.fill(orw::kNoWeapon);
        const auto mem = mod.memory();
        const std::uint32_t v = state(mod);
        if (!valid(v)) return;
        int n = mem.read<std::int32_t>(v + 0x740);
        if (n < 0 || n > 64) return;
        const std::int32_t price_text = n > 0 ? mem.read<std::int32_t>(v + 0x140 + 12) : 3291;
        std::string added;
        // 0.27.0: ammo entries after the game's last ammo entry (the game's later ones move down).
        int at = 0;
        std::int32_t ammo_text = price_text;
        for (int i = 0; i < n; ++i) {
            const std::uint32_t e = v + 0x140u + 0x18u * static_cast<std::uint32_t>(i);
            if (mem.read<std::int32_t>(e + 4) == 1) {
                at = i + 1;
                ammo_text = mem.read<std::int32_t>(e + 12);
            }
        }
        for (orw::Handle h = 1; h <= registry.size() && n < 64; ++h) {
            if (!sells_ammo(registry, h)) continue;
            for (int i = n; i > at; --i) {  // move entries at..n-1 down one
                const std::uint32_t to = v + 0x140u + 0x18u * static_cast<std::uint32_t>(i);
                for (std::uint32_t w = 0; w < 0x18; w += 4) mem.write<std::int32_t>(to + w, mem.read<std::int32_t>(to - 0x18 + w));
                entry[i] = entry[i - 1];
            }
            const std::uint32_t e = v + 0x140u + 0x18u * static_cast<std::uint32_t>(at);
            mem.write<std::int32_t>(e, kProxy);
            mem.write<std::int32_t>(e + 4, 1);
            mem.write<std::int32_t>(e + 8, backend.look_class(registry, h));
            mem.write<std::int32_t>(e + 12, ammo_text);
            mem.write<std::int32_t>(e + 16, 0);
            mem.write<std::int32_t>(e + 20, 0);
            entry[at] = h;
            added += (added.empty() ? "" : ", ") + registry.def(h)->id + " ammo at " + std::to_string(at);
            ++at;
            ++n;
        }
        for (orw::Handle h = 1; h <= registry.size() && n < 64; ++h) {
            if (registry.state(h)->owned || registry.def(h)->price <= 0) continue;
            // 0.37.0: from its planet on, as the base game adds weapons (visited flags 0x1A7BC8).
            const std::int32_t planet = registry.def(h)->vendor_planet;
            if (planet > 0 && planet < 64 && mem.read<std::uint8_t>(orw::rac2::ui().visited + static_cast<std::uint32_t>(planet)) == 0) continue;
            const std::uint32_t e = v + 0x140u + 0x18u * static_cast<std::uint32_t>(n);
            mem.write<std::int32_t>(e, kProxy);
            mem.write<std::int32_t>(e + 4, 0);
            mem.write<std::int32_t>(e + 8, backend.look_class(registry, h));
            mem.write<std::int32_t>(e + 12, price_text);
            mem.write<std::int32_t>(e + 16, 0);
            mem.write<std::int32_t>(e + 20, 0);
            entry[n] = h;
            added += (added.empty() ? "" : ", ") + registry.def(h)->id + " at " + std::to_string(n);
            ++n;
        }
        mem.write<std::int32_t>(v + 0x740, n);
        if (!added.empty()) log("vendor: added " + added);
    }

    // Vendor_Price: ours under the cursor costs its price.
    bool price(openrac::Mod& mod, const orw::Registry& registry, std::int32_t* out) const {
        const orw::Handle h = weapon_at_cursor(mod);
        if (h == orw::kNoWeapon) return false;
        *out = registry.def(h)->price;
        return true;
    }

    // A text of our own, in a port text slot: its game address.
    std::int32_t slot_text(openrac::Mod& mod, int slot, const std::string& text) {
        if (!text_tried) {
            text_tried = true;
            text_fn = mod.function<TextById>(orw::rac2::ui().fn_text_by_id);
            log(text_fn ? "vendor: text slots found" : "vendor: text slots not found (stock names stay)");
        }
        if (!text_fn) return 0;
        const std::int32_t at = text_fn(kTextSlot + slot);
        if (at == 0) return 0;
        if (slot >= 0 && slot < 8 && !(slot_logged & (1u << slot))) {  // 0.52.1: each slot's address, once
            slot_logged |= 1u << slot;
            char b[96];
            std::snprintf(b, sizeof b, "text slot %d at %08x", slot, static_cast<unsigned>(at));
            if (log) log(b);
        }
        const auto mem = mod.memory();
        const std::size_t len = std::min<std::size_t>(text.size(), 95);
        for (std::size_t i = 0; i < len; ++i) mem.write<char>(static_cast<std::uint32_t>(at) + static_cast<std::uint32_t>(i), text[i]);
        mem.write<char>(static_cast<std::uint32_t>(at) + static_cast<std::uint32_t>(len), 0);
        return at;
    }

    // Text_ById, after the original (`got` is its answer): ours for row 33's name and description
    // while our entry is under the cursor. Returns the address to give the game.
    std::int32_t text(openrac::Mod& mod, const orw::Registry& registry, orw::rac2::ProxyBackend& backend,
                      std::int32_t id, std::int32_t got) {
        // Learn the colour codes the game puts around a description's name ("\x??Name\x??: ...").
        if (name_open == 0 && got != 0) {
            const auto mem = mod.memory();
            const char c0 = mem.read<char>(static_cast<std::uint32_t>(got));
            if (c0 != 0 && (c0 < 32 || c0 > 126)) {
                for (std::uint32_t i = 1; i < 60; ++i) {
                    const char c = mem.read<char>(static_cast<std::uint32_t>(got) + i);
                    if (c == 0) break;
                    if ((c < 32 || c > 126) && mem.read<char>(static_cast<std::uint32_t>(got) + i + 1) == ':') {
                        name_open = c0;
                        name_close = c;
                        break;
                    }
                }
            }
        }
        if (id >= kTextSlot && id < kTextSlot + 8) return got;
        // 0.52.4: the ids are swapped at the first text asked for a newly chosen entry (0.52.3 did
        // it each tick, so the name box drew the description for a frame first).
        const bool was_swapped = ids_swapped;
        tick_text_ids(mod, registry, backend);
        // This very ask used the old shared id. 0.52.5: it is the name box's (0.52.4 answered the
        // description and the PAL name box still showed it for a frame); the top bar asks after
        // the swap, with slot 1's id.
        if (ids_swapped && !was_swapped && id == static_cast<std::int32_t>(saved_08) && text_fn) {
            const std::int32_t at = text_fn(kTextSlot);  // filled by tick_text_ids
            if (at != 0) return at;
        }
        const orw::Handle h = at_cursor(mod);
        if (h == orw::kNoWeapon) return got;
        const std::uint32_t names = backend.proxy_row_u32(0x48 & ~3u);
        const std::uint32_t texts = backend.proxy_row_u32(0x44);
        const auto name_id = static_cast<std::int16_t>(names & 0xFFFF);  // +0x48
        const auto text_id = static_cast<std::int16_t>(texts >> 16);     // +0x46 (decomp PreviewInfo.text)
        const orw::WeaponDef* d = registry.def(h);
        const std::string& name = registry.name(h);
        // 0.52.1: PAL showed the description in the name box too: which ids the vendor asks while
        // our entry is under the cursor, once each (16 at most).
        if (asked_logged.size() < 16 && asked_logged.insert(id | (drawing ? 0x100000 : 0)).second) {
            char b[160];
            std::snprintf(b, sizeof b, "vendor: text id 0x%X asked for %s%s (row 33 name id 0x%X, text id 0x%X; game's text at %08x)",
                          static_cast<unsigned>(id & 0xFFFF), d->id.c_str(), drawing ? " in the list's draw" : "", static_cast<unsigned>(name_id & 0xFFFF),
                          static_cast<unsigned>(text_id & 0xFFFF), static_cast<unsigned>(got));
            if (log) log(b);
        }
        if (id == name_id) return slot_text(mod, 0, name);
        if (id == text_id) {
            std::string t = name_open ? std::string(1, name_open) + name + std::string(1, name_close) : name;
            return slot_text(mod, 1, t + ": " + d->description);
        }
        return got;
    }

    // Vendor_DrawList around the original. 0.26.1: DrawVendorItemSelectList reads an entry's icon
    // (GetIconFrame of its row's +0x3C) BEFORE it asks its colour, so row 33's icon is set for the
    // first entry here and, at each colour call, for the entry drawn next (0.26.0 set it for the
    // entry just asked, one too late: every custom entry showed the bound weapon's icon).
    void draw_begin(openrac::Mod& mod, const orw::Registry& registry, orw::rac2::ProxyBackend& backend) {
        const std::uint32_t v = state(mod);
        drawing = valid(v);
        if (!drawing) return;
        const int c = mod.memory().read<std::int32_t>(v + 0x80);
        draw_first = c > 5 ? c - 5 : 0;
        draw_index = draw_first;
        icon_changed = false;
        show_icon_of(mod, registry, backend, draw_first);
    }
    void draw_end(orw::rac2::ProxyBackend& backend) {
        if (icon_changed) {
            backend.set_proxy_row_u32(0x3C, icon_saved);
            backend.set_proxy_row_u32(0x04, version_saved);
        }
        icon_changed = false;
        drawing = false;
    }
    // Row 33's icon for entry i: its weapon's when it is ours, else the row's own.
    void show_icon_of(openrac::Mod& mod, const orw::Registry& registry, orw::rac2::ProxyBackend& backend, int i) {
        if (i < 0 || i >= 64) return;
        const std::uint32_t v = state(mod);
        const bool ours = mod.memory().read<std::int32_t>(v + 0x140u + 0x18u * static_cast<std::uint32_t>(i)) == kProxy &&
                          entry[i] != orw::kNoWeapon;
        if (!ours) {
            if (icon_changed) {
                backend.set_proxy_row_u32(0x3C, icon_saved);
                backend.set_proxy_row_u32(0x04, version_saved);
            }
            return;
        }
        if (!icon_changed) {
            icon_saved = backend.proxy_row_u32(0x3C);
            version_saved = backend.proxy_row_u32(0x04);
            icon_changed = true;
        }
        // 0.27.1: the colour too. The draw reads the version (+0x04) after the icon and before it
        // asks the colour, so it is set one ahead with the icon (0.27.0 left the bound weapon's on
        // every custom entry).
        const auto ver = static_cast<std::uint32_t>(backend.look_version(registry, entry[i]) & 0xFF);
        backend.set_proxy_row_u32(0x04, (version_saved & 0xFFFFFF00u) | ver);
        // The icon is the u16 at +0x3C (the word's low half); +0x3E is kept.
        backend.set_proxy_row_u32(0x3C, (icon_saved & 0xFFFF0000u) | (backend.icon_of(registry, entry[i]) & 0xFFFFu));
    }
    // Item_VersionColor during the draw: entry draw_index has been read; set up the next one.
    void colour_asked(openrac::Mod& mod, const orw::Registry& registry, orw::rac2::ProxyBackend& backend) {
        if (!drawing) return;
        ++draw_index;
        show_icon_of(mod, registry, backend, draw_index);
    }

    // Item_Give(33) while ours is under the cursor: the purchase. Returns true when handled.
    bool give(openrac::Mod& mod, orw::Registry& registry, std::int32_t id) {
        if (id != kProxy) return false;
        const orw::Handle h = weapon_at_cursor(mod);
        if (h == orw::kNoWeapon) return false;
        log("vendor: bought " + registry.def(h)->id + ": " + orw::to_string(registry.grant(h)));
        return true;
    }
};

}  // namespace vendor_native
