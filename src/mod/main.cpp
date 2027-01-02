// openrac-weapons, Phase 4b prototype (docs/07-phase4-plan.md, docs/10-phase4b-plan.md).
//
// The core registry (src/core) plus the RaC2 proxy backend (src/backend/rac2): two test weapons,
// each with its own ammo, cooldown, experience and levels, shown through the one borrowed item id
// 33. Kills made with a custom weapon raise its own experience (Moby_RecordDeath, shot tracking),
// kept in the mod's save sidecar. A tab of its own in OpenRAC's menu ("Custom weapons") puts either
// in hand and buys ammo; a small overlay HUD shows the one in hand.
//
// Runs on all three discs (NTSC-U v1.01, PAL, NTSC-U v2.00): each one's borrowed id passed the
// runtime check (docs/04-probe-results.md). A disc not in kVerifiedDiscs loads with weapons off.
#include "openrac/games/rac2.hpp"
#include "openrac/mod.hpp"

#include "backend/rac2/discs.hpp"
#include "backend/rac2/proxy_backend.hpp"
#include "backend/rac2/sdk_engine.hpp"
#include "core/registry.hpp"
#include "openrac-weapons/service.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <set>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cctype>
#include <functional>
#include <array>

#include "menu_pages.hpp"
#include "icon_store.hpp"
#include "vendor_native.hpp"
#include "ammo_drops.hpp"  // 0.56.0
#include "model_files.hpp"   // 0.59.0
#include "weapon_desc.hpp"   // 0.59.0
#include "disc_check.hpp"     // 0.46.0: read-only, docs/24 A2
#include "weapon_picture.hpp"
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb/stb_image.h"
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace {

namespace r2 = orw::rac2;

constexpr const char* kModId = "custom-weapon-framework";  // 0.57.0 (was openrac-weapons)
// The compiled version; tools/verify_release.py holds it to openrac-mod.json's.
constexpr const char* kModVersion = "0.70.0";
constexpr const char* kLogPrefix = "[orw] ";
// Discs whose borrowed id passed the runtime check.
constexpr const char* kVerifiedDiscs[] = {"ntsc", "pal", "ntsc2"};

// Pad report bits (docs/scripts.md, "The pad report"): a bit is clear while its button is held.
constexpr std::uint16_t kPadCircle = 0x2000;  // fire in Going Commando's default controls
constexpr int kCirclePressure = 11;

openrac::Mod* g_mod = nullptr;
float g_wheel_name_x = 0.0f, g_wheel_name_y = 0.0f;  // settings wheel_name_x/y (0.19.0)
std::unique_ptr<menu_pages::Pages> g_pages;  // NTSC-U v1.01 only
bool g_vendor_on = true;  // setting vendor (0.26.0)
bool g_vendor_hooked = false;  // NTSC-U only
vendor_native::Vendor s_vendor;
const r2::Disc* g_disc = nullptr;
orw::Registry g_registry;
std::unique_ptr<r2::SdkEngine> g_engine;
std::unique_ptr<r2::ProxyBackend> g_backend;

orw::Handle g_weapon_a = orw::kNoWeapon;
orw::Handle g_weapon_b = orw::kNoWeapon;
orw::Handle g_weapon_c = orw::kNoWeapon;

bool g_debug_grant = false;  // 0.57.0: the developer setting's (test weapons given when bound)
// 0.57.0: setting "developer": the test weapons, the developer menu tab and the settings in the
// Developer section. Off: those settings read as their defaults.
bool g_developer = false;
template <class T>
T dev_setting(const char* key, T off);
bool g_hud = false;         // 0.54.0: the overlay panel, off by default (the game's own box is used)
bool g_native_hud = true;   // 0.54.0: the game's weapon box shows the custom weapon's XP bar
bool g_verified = false;

// What the overlay draws, made on the game's thread each tick (the overlay may run on the
// window's thread, so it reads only this copy).
struct HudSnapshot {
    bool show = false;
    std::string name;
    std::string ammo;
    std::string level;
    float progress = 0.0f;   // 0..1 to the next level; < 0 at the last level
    int level_up_ticks = 0;  // "LEVEL UP" shown while above 0
};
std::mutex g_hud_mutex;
HudSnapshot g_hud_snapshot;
int g_level_up_ticks = 0;

// The mod's tab in OpenRAC's menu. Presses reach the mod at the tick boundary after the menu
// closes (the menu pauses the game); the tick then carries them out.
enum MenuAction : std::uint32_t {
    kMenuA = 1,
    kMenuB,
    kMenuRelease,
    kMenuRefill,
    kMenuRevokeA,
    kMenuRevokeB,
    kMenuBuyA,
    kMenuBuyB,
    kMenuXpA,
    kMenuXpB,
    kMenuInfoHand,
    kMenuInfoA,
    kMenuInfoB,
    kMenuInfoLevelA,
    kMenuInfoLevelB,
    kMenuC,
    kMenuInfoC,
    kMenuInfoModel,
    kMenuXpC,
    kMenuInfoLevelC,
    kMenuProbeHit,
    kMenuProbeKill,
    kMenuRevokeC,
    kMenuPick,  // 0.62.0: which mod's weapon the "Picked weapon" rows are about
};
bool g_menu = false;
bool g_menu_request = false;
orw::Handle g_menu_want = orw::kNoWeapon;
bool g_menu_refill = false;
float g_probe_damage = 0.0f;  // phase 4c-1: a hit to post this tick (0 none)
int g_hits_logged = 0;
orw::Handle g_menu_buy = orw::kNoWeapon;
orw::Handle g_menu_revoke = orw::kNoWeapon;  // 0.24.0: to test buying at the vendor
std::vector<orw::Handle> g_menu_xp;  // one for each press: the menu pauses the game, so they come together
std::uint64_t g_menu_shown_revision = ~0ull;
std::uint64_t g_saved_revision = ~0ull;

void log(const std::string& line) { g_mod->info(kLogPrefix + line); }

bool disc_verified(const char* version) {
    for (const char* v : kVerifiedDiscs) {
        if (std::strcmp(v, version) == 0) return true;
    }
    return false;
}

// ---- a weapon's own model from an installed game's prepared data (phase 4b) ----
//
// It is RaC1 game data, so it is never shipped: OpenRAC's prepared RaC1 data has it as a .glb
// (port/<version>/level_00/mobys/moby_168.glb, its textures beside it under textures/). The mod
// copies it, with the pictures its .glb names, into its own folder, where prop_create reads.
// 0.59.0: or a .glb of the weapon mod's own.
namespace fs = std::filesystem;
using model_files::read_file;
using model_files::write_file;
std::string g_model_status = "not tried";

// 0.28.2: the centre of a .glb's vertices, from the min/max of its 3-number accessors (positions;
// normals stay within -1..1 and barely widen it). Node transforms are not applied. Used to spin the
// vendor's preview about the model's middle rather than its origin (the grip).
// 0.31.0: out[3] = the length of the box's diagonal (the mesh's size, for fitting the preview).
bool glb_centre(const std::vector<char>& glb, float out[4]) {
    if (glb.size() < 20 || std::memcmp(glb.data(), "glTF", 4) != 0) return false;
    std::uint32_t len = 0;
    std::memcpy(&len, glb.data() + 12, 4);
    if (len > glb.size() - 20 || std::memcmp(glb.data() + 16, "JSON", 4) != 0) return false;
    const std::string json(glb.data() + 20, len);
    float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
    bool any = false;
    const auto read3 = [&](std::size_t at, float v[3]) {
        const std::size_t open = json.find('[', at);
        const std::size_t close = open == std::string::npos ? open : json.find(']', open);
        if (close == std::string::npos || close - open > 200) return false;
        float a = 0, b = 0, c = 0;
        char extra = 0;
        const std::string body = json.substr(open + 1, close - open - 1);
        if (std::sscanf(body.c_str(), "%f , %f , %f %c", &a, &b, &c, &extra) != 3) return false;
        v[0] = a, v[1] = b, v[2] = c;
        return true;
    };
    std::size_t at = 0;
    while ((at = json.find("\"min\"", at)) != std::string::npos) {
        float mn[3], mx[3];
        const std::size_t end = json.find('}', at);
        const std::size_t mpos = json.find("\"max\"", json.rfind('{', at));
        if (mpos != std::string::npos && mpos < end && read3(at, mn) && read3(mpos, mx)) {
            for (int i = 0; i < 3; ++i) lo[i] = std::min(lo[i], mn[i]), hi[i] = std::max(hi[i], mx[i]);
            any = true;
        }
        at += 5;
    }
    if (!any) return false;
    for (int i = 0; i < 3; ++i) out[i] = 0.5f * (lo[i] + hi[i]);
    out[3] = std::sqrt((hi[0] - lo[0]) * (hi[0] - lo[0]) + (hi[1] - lo[1]) * (hi[1] - lo[1]) + (hi[2] - lo[2]) * (hi[2] - lo[2]));
    return true;
}
float g_model_centre[4] = {0, 0, 0, 0};
bool g_model_centre_ok = false;

// Copies a model, with the pictures its .glb names, into this mod's folder, where prop_create reads
// it, from an installed game's prepared data (port/<version>/<source>, the first version that has
// it) to models/<game>/<source>; or, since 0.59.0 and with no `game`, from the folder of the mod
// that registers the weapon (<plugins folder>/<owner>/<source>) to models/<owner>/<source>.
// Returns that path, or "" (g_model_status says why).
std::string prepare_model(openrac::Mod& mod, const std::string& owner, const std::string& game,
                          const std::string& source_rel) {
    const std::string& from = game.empty() ? owner : game;
    const fs::path rel = fs::u8path(source_rel).lexically_normal();
    if (!model_files::one_folder(from) || !model_files::inside(rel)) {
        g_model_status = std::string("not a .glb under ") + (game.empty() ? "the mod's folder: " : "port/<version>/: ") + source_rel;
        return "";
    }
    const std::string plugins = mod.plugins_folder();
    const fs::path own = fs::u8path(plugins) / kModId;
    if (plugins.empty() || !fs::exists(own / "openrac-mod.json")) {
        g_model_status = "cannot find this mod's folder (" + plugins + ")";
        return "";
    }
    std::error_code ec;
    fs::path source;
    if (game.empty()) {
        source = fs::u8path(plugins) / fs::u8path(owner) / rel;
        if (!fs::exists(source, ec)) {
            g_model_status = "no " + source.u8string();
            return "";
        }
    } else {
        std::string data;
        const int got = mod.game_data_dir(game.c_str(), data);
        if (got <= 0) {
            g_model_status = got == 0 ? game + " is not installed or prepared"
                                      : "this OpenRAC cannot read " + game + "'s data (is it in reads_games?)";
            return "";
        }
        for (const auto& dir : fs::directory_iterator(fs::u8path(data) / "port", ec)) {
            const fs::path glb = dir.path() / rel;
            if (fs::exists(glb, ec)) {
                source = glb;
                break;
            }
        }
        if (source.empty()) {
            g_model_status = "no port/<version>/" + rel.generic_u8string() + " in " + data;
            return "";
        }
    }
    int pictures = 0;
    const std::string wrong = model_files::copy(source, rel, own / "models" / fs::u8path(from), &pictures);
    if (!wrong.empty()) {
        g_model_status = wrong;
        return "";
    }
    const std::vector<char> glb = read_file(source);
    g_model_centre_ok = glb_centre(glb, g_model_centre);
    g_model_status = "from " + source.u8string() + " (" + std::to_string(glb.size()) + " bytes, " +
                     std::to_string(pictures) + " pictures)";
    return "models/" + from + "/" + rel.generic_u8string();
}

// Setting "hide_mode": how the held Lancer is hidden under a custom weapon's own model.
template <class T>
T dev_setting(const char* key, T off) {
    return g_developer ? g_mod->setting<T>(key) : off;
}

// 0.57.0: always both (moby_hide + moby_visuals(-1)): only both together hide it (phase 4b).
void apply_hide_mode() { g_engine->set_hide_mode(0); }
// 0.39.0 (docs/22): each weapon's own Weapons-screen picture, made at registration.
// 0.61.0: by weapon and level (1 up), level 0 being the weapon's own for the levels without one.
std::map<std::pair<orw::Handle, std::uint32_t>, weapon_picture::Picture> g_pictures;
// The levels' own, not made yet: each takes a third of a second, so only once it is to be shown.
std::map<std::pair<orw::Handle, std::uint32_t>, std::string> g_level_pictures;  // the path

// 0.41.0: a PNG as RGBA; a relative path is under <plugins folder>/<owner>/. Empty on failure
// (logged, with `what` naming it).
std::vector<std::uint8_t> read_png(const std::string& what, const std::string& owner, const std::string& path, int* w,
                                   int* hh) {
    namespace fs = std::filesystem;
    fs::path p = fs::u8path(path);
    if (p.is_relative()) {
        const std::string plugins = g_mod->plugins_folder();
        if (plugins.empty()) {
            log(what + ": no plugins folder for " + path);
            return {};
        }
        p = fs::u8path(plugins) / fs::u8path(owner) / p;
    }
    std::ifstream in(p, std::ios::binary);
    std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.empty()) {
        log(what + ": " + p.string() + " not found");
        return {};
    }
    int n = 0;
    unsigned char* px = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), w, hh, &n, 4);
    if (px == nullptr) {
        log(what + ": " + p.string() + " is not a PNG this can read");
        return {};
    }
    std::vector<std::uint8_t> out(px, px + static_cast<std::size_t>(*w) * static_cast<std::size_t>(*hh) * 4);
    stbi_image_free(px);
    log(what + ": " + p.string() + " (" + std::to_string(*w) + "x" + std::to_string(*hh) + ")");
    return out;
}

void load_picture(orw::Handle h, const std::string& owner, const std::string& path, std::uint32_t level = 0) {
    int w = 0, hh = 0;
    const std::string what = "picture of " + g_registry.def(h)->id + (level > 0 ? " at level " + std::to_string(level) : "");
    const std::vector<std::uint8_t> px = read_png(what, owner, path, &w, &hh);
    if (px.empty()) return;
    weapon_picture::Picture pic;
    std::string why;
    const bool ok = weapon_picture::make(px.data(), w, hh, &pic, &why);
    if (!ok) {
        log(what + ": " + why);
        return;
    }
    g_pictures[{h, level}] = std::move(pic);
}

// 0.41.0 (docs/23): each weapon's own icon, kept by the framework and put into the game's icon
// tables in one batch after each level load.
icon_store::Store g_icons;

bool set_icon_rgba(orw::Handle h, const std::uint8_t* rgba, int w, int hh) {
    icon_store::Icon icon;
    std::string why;
    if (!icon_store::make(rgba, w, hh, &icon, &why)) {
        log("icon of " + g_registry.def(h)->id + ": " + why);
        return false;
    }
    g_icons.set(h, icon);
    log("icon of " + g_registry.def(h)->id + ": kept (key " + std::to_string(icon_store::Store::key_of(h)) +
        " from the next level load)");
    return true;
}

void load_icon(orw::Handle h, const std::string& owner, const std::string& path) {
    int w = 0, hh = 0;
    const std::vector<std::uint8_t> px = read_png("icon picture of " + g_registry.def(h)->id, owner, path, &w, &hh);
    if (!px.empty()) set_icon_rgba(h, px.data(), w, hh);
}



void register_test_weapons() {
    using r2::ProxyBackend;
    // Experience is in the game's own units (the per-item XP array's, compared by the game as
    // value >> 5), so a kill is worth to a custom weapon what it is worth to the look's weapon.
    orw::WeaponDef a;
    a.id = "custom-weapon-framework/test-a";
    a.name = "Test Rifle";
    a.description = "Phase 4 test: Lancer look, fast shots, four levels with more ammo each.";
    a.presentation = ProxyBackend::look(30);
    a.max_ammo = 120;
    a.starting_ammo = 120;
    a.cooldown_seconds = 0.15f;
    a.flags = orw::kFlagDryFire;  // holdable when empty, as the game's own weapons are
    a.level_xp = {3000, 9000, 20000};
    a.level_max_ammo = {120, 150, 180, 200};
    a.ammo_price = 10;
    a.price = 5000;  // 0.24.0: sold at the vendor's custom page
    // 0.69.0: a test of it: sold only at Barlow's Gadgetron vendor (the Lobber only at the others).
    a.at_megacorp = false;
    a.at_gadgetron = true;

    orw::WeaponDef b;
    b.id = "custom-weapon-framework/test-b";
    b.name = "Test Lobber";
    b.description = "Phase 4 test: Gravity Bomb look, slow bombs; its look changes at level 3.";
    b.presentation = ProxyBackend::look(42);
    b.max_ammo = 12;
    b.starting_ammo = 12;
    b.cooldown_seconds = 1.0f;
    b.flags = orw::kFlagDryFire;
    b.level_xp = {2000, 6000};
    b.level_max_ammo = {12, 16, 20};
    b.level_presentation = {0, 0, ProxyBackend::look(42, ProxyBackend::kMaxVersions)};  // its last row
    b.ammo_price = 100;
    b.price = 15000;
    // 0.40.0: a test of vendor_planet: sold once Siberius (7) has been visited.
    b.vendor_planet = 7;

    for (auto [def, out] : {std::pair{&a, &g_weapon_a}, std::pair{&b, &g_weapon_b}}) {
        if (!ProxyBackend::valid_presentations(*def)) {
            log("register " + def->id + ": a look this backend cannot show");
            continue;
        }
        const orw::Result r = g_registry.register_weapon(kModId, *def, out);
        log("register " + def->id + ": " + orw::to_string(r));
    }
    // 0.39.0: the test weapons' pictures (the mod's assets/pictures).
    if (g_weapon_a != orw::kNoWeapon) load_picture(g_weapon_a, kModId, "assets/pictures/test-rifle.png");
    if (g_weapon_b != orw::kNoWeapon) load_picture(g_weapon_b, kModId, "assets/pictures/test-lobber.png");
    // 0.41.0: and their icons (assets/icons), so several custom icons are shown at once.
    if (g_weapon_a != orw::kNoWeapon) load_icon(g_weapon_a, kModId, "assets/icons/test-rifle.png");
    if (g_weapon_b != orw::kNoWeapon) load_icon(g_weapon_b, kModId, "assets/icons/test-lobber.png");
}

// 0.65.0: Developer mode's numbered weapons (setting extra_test_weapons), to see several pages of
// custom weapons without that many mods: plain Lancer looks, owned while the setting is on.
// 0.66.0: with extra_test_weapons_for_sale they start unowned instead (each time a save is loaded),
// to be bought at the vendor.
std::vector<orw::Handle> g_extra_weapons;
bool g_extra_for_sale = false;
bool g_extra_take_away = true;

// A 32 by 32 picture of `number` (two digits), in one of six colours.
std::vector<std::uint8_t> number_icon(int number) {
    static constexpr std::uint16_t kDigit[10] = {0x7B6F, 0x2C97, 0x73E7, 0x73CF, 0x5BC9, 0x79CF, 0x79EF, 0x7249, 0x7BEF, 0x7BCF};
    static constexpr std::uint32_t kColour[6] = {0x4FC3F7, 0x66E07A, 0xFFD54F, 0xFF9A3C, 0xFF7AD9, 0xC07BFF};
    std::vector<std::uint8_t> px(32 * 32 * 4, 0);
    const std::uint32_t c = kColour[number % 6];
    for (int d = 0; d < 2; ++d) {
        const std::uint16_t bits = kDigit[d == 0 ? number / 10 % 10 : number % 10];  // 3 by 5, top left first
        for (int y = 0; y < 20; ++y)
            for (int x = 0; x < 12; ++x) {
                if (((bits >> (14 - (y / 4 * 3 + x / 4))) & 1) == 0) continue;
                std::uint8_t* t = &px[static_cast<std::size_t>(((y + 6) * 32 + x + 3 + d * 14) * 4)];
                t[0] = static_cast<std::uint8_t>(c >> 16);
                t[1] = static_cast<std::uint8_t>(c >> 8);
                t[2] = static_cast<std::uint8_t>(c);
                t[3] = 255;
            }
    }
    return px;
}

// 0.68.0: with `grouped` (setting extra_test_weapon_groups), of every four one is in Group A, one in
// Group B, one in Group A spelled another way, and one in none.
void register_extra_weapons(int count, bool grouped) {
    static constexpr const char* kGroups[4] = {"Group A", "Group B", "group-a", ""};
    for (int i = 1; i <= std::min(count, 72); ++i) {
        const std::string number = (i < 10 ? "0" : "") + std::to_string(i);
        orw::WeaponDef d;
        d.id = std::string(kModId) + "/extra-" + number;
        d.name = "Test " + number;
        d.description = "Developer mode: a numbered weapon, to fill the weapon pages.";
        d.presentation = r2::ProxyBackend::look(30);
        d.max_ammo = d.starting_ammo = 100 + i;
        d.cooldown_seconds = 0.2f;
        d.price = 10 * i;
        d.ammo_price = 1;
        d.flags = orw::kFlagDryFire;
        if (grouped) d.page_group = kGroups[(i - 1) % 4];
        orw::Handle h = orw::kNoWeapon;
        const orw::Result r = g_registry.register_weapon(kModId, d, &h);
        if (r != orw::Result::Ok) {
            log("register " + d.id + ": " + orw::to_string(r));
            continue;
        }
        g_extra_weapons.push_back(h);
        set_icon_rgba(h, number_icon(i).data(), 32, 32);
    }
}

// Saves the registry into the mod's save sidecar when anything in it changed.
// Phase 5 step 2b: the quick select slots' weapons follow the registry's bytes as a trailer,
// [ids: 8 x (u8 length, bytes)] "OQS1" [u32 trailer length], read from the end, so a save of an
// older version (no trailer) still loads, and the registry's own reader stops before it.
constexpr char kQuickTag[4] = {'O', 'Q', 'S', '1'};
std::uint32_t g_saved_quick_revision = 0xFFFFFFFFu;
std::string g_logged_summary = "?";
std::string quick_summary();

std::array<std::string, 8> g_saved_quick_ids;

void store_save_data() {
    // 0.53.0: the slots' ids are compared too: another mod's set_slot_weapon changes the map
    // without a revision (it may call it every pad report).
    const std::array<std::string, 8> ids = g_backend->quick_ids(g_registry);
    if (g_registry.revision() == g_saved_revision && g_backend->quick_revision() == g_saved_quick_revision &&
        ids == g_saved_quick_ids)
        return;
    g_saved_revision = g_registry.revision();
    g_saved_quick_revision = g_backend->quick_revision();
    g_saved_quick_ids = ids;
    std::vector<std::uint8_t> data = g_registry.save();
    const std::size_t start = data.size();
    for (const std::string& id : ids) {
        const std::size_t n = std::min<std::size_t>(id.size(), 255);
        data.push_back(static_cast<std::uint8_t>(n));
        data.insert(data.end(), id.begin(), id.begin() + static_cast<std::ptrdiff_t>(n));
    }
    data.insert(data.end(), kQuickTag, kQuickTag + 4);
    const auto len = static_cast<std::uint32_t>(data.size() - start + 4);
    for (int i = 0; i < 4; ++i) data.push_back(static_cast<std::uint8_t>(len >> (8 * i)));
    if (!g_mod->save_data_set(data)) {
        log("save_data_set refused");
        return;
    }
    const std::string summary = quick_summary();
    if (summary != g_logged_summary) {
        g_logged_summary = summary;
        log("save data now " + std::to_string(data.size()) + " bytes, quick select " + summary);
    }
}

std::string quick_summary() {
    std::string out;
    const auto ids = g_backend->quick_ids(g_registry);
    for (int i = 0; i < 8; ++i) {
        if (ids[i].empty()) continue;
        out += (out.empty() ? "" : ", ") + std::to_string(i) + "=" + ids[i];
    }
    return out.empty() ? "none" : out;
}

// The quick select trailer of a save's data, if it has one.
bool read_quick_trailer(const std::vector<std::uint8_t>& data, std::array<std::string, 8>& ids) {
    if (data.size() < 8 || std::memcmp(data.data() + data.size() - 8, kQuickTag, 4) != 0) return false;
    std::uint32_t len = 0;
    for (int i = 0; i < 4; ++i) len |= static_cast<std::uint32_t>(data[data.size() - 4 + i]) << (8 * i);
    if (len < 8 || len > data.size()) return false;
    std::size_t at = data.size() - len;
    const std::size_t end = data.size() - 8;
    for (std::string& id : ids) {
        if (at >= end) return false;
        const std::size_t n = data[at++];
        if (n > end - at) return false;
        id.assign(reinterpret_cast<const char*>(data.data() + at), n);
        at += n;
    }
    return at == end;
}

void bind(orw::Handle h) {
    if (h != orw::kNoWeapon && g_debug_grant && !g_registry.state(h)->owned) {
        log("debug grant " + g_registry.def(h)->id + ": " + orw::to_string(g_registry.grant(h)));
    }
    const orw::Result r = g_backend->request_hand(g_registry, h);
    log(std::string("request ") + (h == orw::kNoWeapon ? "none" : g_registry.def(h)->id) + ": " +
        orw::to_string(r));
}

std::string ammo_text(orw::Handle h) {
    const orw::WeaponState* st = g_registry.state(h);
    if (!st) return "not registered";
    if (!st->owned) return "not owned";
    return std::to_string(st->ammo) + "/" + std::to_string(g_registry.max_ammo(h));
}

std::string level_text(orw::Handle h) {
    const orw::WeaponState* st = g_registry.state(h);
    if (!st) return "not registered";
    std::uint32_t into = 0, span = 0;
    g_registry.level_progress(h, &into, &span);
    std::string t = "level " + std::to_string(st->level) + ", XP " + std::to_string(st->xp);
    t += span == 0 ? " (max)" : " (" + std::to_string(into) + "/" + std::to_string(span) + " to next)";
    return t;
}

void make_hud_snapshot() {
    HudSnapshot hud;
    const orw::Handle h = g_backend->in_hand();
    if (g_level_up_ticks > 0) --g_level_up_ticks;
    if (g_hud && h != orw::kNoWeapon) {
        const orw::WeaponState* st = g_registry.state(h);
        hud.show = true;
        hud.name = g_registry.name(h);
        hud.ammo = g_registry.max_ammo(h) > 0 ? std::to_string(st->ammo) + " / " + std::to_string(g_registry.max_ammo(h))
                                              : "endless";
        hud.level = "Lv " + std::to_string(st->level);
        std::uint32_t into = 0, span = 0;
        g_registry.level_progress(h, &into, &span);
        hud.progress = span == 0 ? -1.0f : static_cast<float>(into) / static_cast<float>(span);
        hud.level_up_ticks = g_level_up_ticks;
    }
    std::lock_guard<std::mutex> lock(g_hud_mutex);
    g_hud_snapshot = std::move(hud);
}

// The overlay HUD: a small panel at the bottom left while a custom weapon is in hand.
void draw_hud(const openrac_overlay* o) {
    HudSnapshot hud;
    {
        std::lock_guard<std::mutex> lock(g_hud_mutex);
        hud = g_hud_snapshot;
    }
    if (!hud.show || o == nullptr) return;
    constexpr float x = 16.0f, y = 372.0f, w = 168.0f, h = 52.0f;
    o->rect(o->context, x, y, w, h, 0x101820B0u);
    o->rect(o->context, x, y, 3.0f, h, 0x4FC3F7FFu);
    o->text(o->context, x + 10.0f, y + 5.0f, 13.0f, 0xFFFFFFFFu, hud.name.c_str());
    o->text(o->context, x + 10.0f, y + 21.0f, 11.0f, 0xFFE082FFu, hud.ammo.c_str());
    const float lw = o->text_width(o->context, 11.0f, hud.level.c_str());
    o->text(o->context, x + w - 10.0f - lw, y + 21.0f, 11.0f, 0xFFFFFFFFu, hud.level.c_str());
    // The XP bar to the next level (full and gold at the last level).
    const float bx = x + 10.0f, by = y + 39.0f, bw = w - 20.0f, bh = 5.0f;
    o->rect(o->context, bx, by, bw, bh, 0x00000099u);
    const float p = hud.progress < 0.0f ? 1.0f : std::min(std::max(hud.progress, 0.0f), 1.0f);
    o->rect(o->context, bx, by, bw * p, bh, hud.progress < 0.0f ? 0xFFC107FFu : 0x4FC3F7FFu);
    if (hud.level_up_ticks > 0) {
        const char* up = "LEVEL UP";
        const float uw = o->text_width(o->context, 14.0f, up);
        o->text(o->context, x + (w - uw) / 2.0f, y - 20.0f, 14.0f, 0xFFC107FFu, up);
    }
}

// 0.62.0: the weapons other mods registered, in the menu's order.
std::vector<orw::Handle> others() {
    std::vector<orw::Handle> list;
    for (orw::Handle h : g_registry.sorted()) {
        if (h != g_weapon_a && h != g_weapon_b) list.push_back(h);
    }
    return list;
}

// 0.62.0: keeps g_weapon_c, the weapon the "Picked weapon" rows act on, as the menu's choice has it.
// The choice is filled once, when every mod has registered.
void pick_weapon() {
    static bool s_filled = false;
    if (!g_registry.closed()) return;
    const std::vector<orw::Handle> list = others();
    if (list.empty()) return;
    if (!s_filled) {
        std::vector<const char*> names;
        std::uint32_t index = 0;
        for (std::size_t i = 0; i < list.size(); ++i) {
            names.push_back(g_registry.def(list[i])->name.c_str());
            if (list[i] == g_weapon_c) index = static_cast<std::uint32_t>(i);
        }
        g_mod->menu_choice(kMenuPick, names.data(), static_cast<std::uint32_t>(names.size()), index);
        s_filled = true;
    }
    const int index = g_mod->menu_value(kMenuPick);
    if (index < 0 || static_cast<std::size_t>(index) >= list.size() || list[index] == g_weapon_c) return;
    g_weapon_c = list[index];
    g_menu_shown_revision = ~0ull;  // its rows show the new one
}

// At the tick boundary: take the menu's presses, and refresh the rows that show state.
void slot_unswap();  // 0.45.0, below
void on_tick_boundary() {
    slot_unswap();  // 0.45.0: a ring/wheel slot's XP bar inputs never outlive the draw
    if (!g_menu) return;
    pick_weapon();  // first: a row pressed after the choice is about the new one
    std::uint32_t action;
    while ((action = g_mod->take_developer_menu_action()) != 0) {
        switch (action) {
        case kMenuA: g_menu_want = g_weapon_a, g_menu_request = true; break;
        case kMenuB: g_menu_want = g_weapon_b, g_menu_request = true; break;
        case kMenuC: g_menu_want = g_weapon_c, g_menu_request = true; break;
        case kMenuRelease: g_menu_want = orw::kNoWeapon, g_menu_request = true; break;
        case kMenuRefill: g_menu_refill = true; break;
        case kMenuRevokeA: g_menu_revoke = g_weapon_a; break;
        case kMenuRevokeB: g_menu_revoke = g_weapon_b; break;
        case kMenuRevokeC: g_menu_revoke = g_weapon_c; break;
        case kMenuBuyA: g_menu_buy = g_weapon_a; break;
        case kMenuBuyB: g_menu_buy = g_weapon_b; break;
        case kMenuXpA: g_menu_xp.push_back(g_weapon_a); break;
        case kMenuXpB: g_menu_xp.push_back(g_weapon_b); break;
        case kMenuXpC: g_menu_xp.push_back(g_weapon_c); break;
        case kMenuProbeHit: g_probe_damage = 1.0f; break;
        case kMenuProbeKill: g_probe_damage = 1000.0f; break;
        default: break;
        }
    }
    const std::uint64_t shown = g_registry.revision() ^ (static_cast<std::uint64_t>(g_registry.active()) << 56);
    if (shown == g_menu_shown_revision) return;
    g_menu_shown_revision = shown;
    const orw::Handle active = g_registry.active();
    const char* hand = !g_verified ? "off on this disc"
                       : g_registry.valid(active) ? g_registry.name(active).c_str()
                                                  : "none";
    g_mod->menu_look(kMenuInfoHand, OPENRAC_DEVELOPER_MENU_INFO, hand);
    g_mod->menu_look(kMenuInfoA, OPENRAC_DEVELOPER_MENU_INFO, ammo_text(g_weapon_a).c_str());
    g_mod->menu_look(kMenuInfoB, OPENRAC_DEVELOPER_MENU_INFO, ammo_text(g_weapon_b).c_str());
    g_mod->menu_look(kMenuInfoLevelA, OPENRAC_DEVELOPER_MENU_INFO, level_text(g_weapon_a).c_str());
    g_mod->menu_look(kMenuInfoLevelB, OPENRAC_DEVELOPER_MENU_INFO, level_text(g_weapon_b).c_str());
    g_mod->menu_look(kMenuInfoC, OPENRAC_DEVELOPER_MENU_INFO, ammo_text(g_weapon_c).c_str());
    g_mod->menu_look(kMenuInfoLevelC, OPENRAC_DEVELOPER_MENU_INFO, level_text(g_weapon_c).c_str());
    g_mod->menu_look(kMenuInfoModel, OPENRAC_DEVELOPER_MENU_INFO,
                     !g_registry.valid(g_weapon_c) ? "no other mod registered one"
                     : !g_registry.def(g_weapon_c)->model.empty() ? "copied" : "none (see log)");
}

void make_menu(openrac::Mod& mod) {
    static const openrac_developer_menu_item items[] = {
        {"Picked weapon", nullptr, kMenuPick, "Other mods' weapons"},
        {"Test Rifle (Lancer look)", nullptr, kMenuA, "Put in hand"},
        {"Test Lobber (Gravity Bomb look)", nullptr, kMenuB, "Put in hand"},
        {"Picked weapon", nullptr, kMenuC, "Put in hand"},
        {"Give the hand back (wrench)", nullptr, kMenuRelease, "Put in hand"},
        {"Refill every weapon (free)", nullptr, kMenuRefill, "Ammo"},
        {"Take Test Rifle away (to buy it at a vendor)", nullptr, kMenuRevokeA, "Vendor (testing)"},
        {"Take Test Lobber away (to buy it at a vendor)", nullptr, kMenuRevokeB, "Vendor (testing)"},
        {"Take the picked weapon away", nullptr, kMenuRevokeC, "Vendor (testing)"},
        {"Buy Test Rifle ammo (10 bolts a round)", nullptr, kMenuBuyA, "Ammo"},
        {"Buy Test Lobber ammo (100 bolts a round)", nullptr, kMenuBuyB, "Ammo"},
        {"Test Rifle: XP to the next level", nullptr, kMenuXpA, "Experience (testing)"},
        {"Test Lobber: XP to the next level", nullptr, kMenuXpB, "Experience (testing)"},
        {"Picked weapon: XP to the next level", nullptr, kMenuXpC, "Experience (testing)"},
        {"In hand", nullptr, kMenuInfoHand, "State"},
        {"Test Rifle ammo", nullptr, kMenuInfoA, "State"},
        {"Test Lobber ammo", nullptr, kMenuInfoB, "State"},
        {"Test Rifle level", nullptr, kMenuInfoLevelA, "State"},
        {"Test Lobber level", nullptr, kMenuInfoLevelB, "State"},
        {"Picked weapon: ammo", nullptr, kMenuInfoC, "State"},
        {"Picked weapon: level", nullptr, kMenuInfoLevelC, "State"},
        {"Picked weapon: model", nullptr, kMenuInfoModel, "State"},
        {"Hit the nearest creature (1 damage) as the held weapon", nullptr, kMenuProbeHit, "Hit probe (phase 4c)"},
        {"Kill the nearest creature (1000 damage) as the held weapon", nullptr, kMenuProbeKill, "Hit probe (phase 4c)"},
    };
    g_menu = mod.developer_menu("Custom weapons", items, sizeof items / sizeof items[0]);
    if (!g_menu) {
        log("this OpenRAC has no mod tabs in its menu: nothing can put the test weapons in hand");
        return;
    }
    for (std::uint32_t row : {kMenuInfoHand, kMenuInfoA, kMenuInfoB, kMenuInfoLevelA, kMenuInfoLevelB, kMenuInfoC, kMenuInfoModel, kMenuInfoLevelC}) {
        mod.menu_look(row, OPENRAC_DEVELOPER_MENU_INFO);
    }
    if (!g_verified) {
        for (std::uint32_t row : {kMenuA, kMenuB, kMenuC, kMenuRelease, kMenuRefill, kMenuRevokeA, kMenuRevokeB, kMenuRevokeC, kMenuBuyA, kMenuBuyB, kMenuXpA, kMenuXpB, kMenuXpC, kMenuProbeHit, kMenuProbeKill}) {
            mod.menu_look(row, OPENRAC_DEVELOPER_MENU_LOCKED);
        }
    }
    mod.on_tick_boundary([](std::uint32_t) { on_tick_boundary(); });
}

// Phase 4c-1 (docs/12-phase4c-plan.md): posts one hit to the nearest live creature with the
// hero's held moby (the hidden Lancer under the Blaster) as the attacker, as the Blaster mod will.
// The game should record the item in hand (33) as the hit's item, so the kill credit of Phase 4
// gives the death's XP to the bound weapon (its `kill:` line), or logs a `death:` line if not.
void probe_hit(float damage) {
    if (!g_mod->has_world()) {
        log("hit probe: this OpenRAC has no world calls");
        return;
    }
    openrac_pose hero{};
    if (!g_mod->hero_pose(hero)) {
        log("hit probe: no hero");
        return;
    }
    const std::uint32_t held = g_engine->held_moby();
    const int attacker = held != 0 ? g_mod->moby_slot_of(held) : -1;
    const int hero_slot = g_mod->figure_slot(-1);
    const openrac_moby* best = nullptr;
    float best_d2 = 0.0f;
    const std::vector<openrac_moby> mobys = g_mod->moby_list();
    for (const openrac_moby& m : mobys) {
        if (!(m.flags & OPENRAC_MOBY_CREATURE) || (m.flags & OPENRAC_MOBY_DEAD) || m.state >= 0x80) continue;
        if (m.slot == hero_slot || m.slot == attacker) continue;
        const float dx = m.position[0] - hero.position[0], dy = m.position[1] - hero.position[1],
                    dz = m.position[2] - hero.position[2];
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (!best || d2 < best_d2) best = &m, best_d2 = d2;
    }
    if (!best) {
        log("hit probe: no live creature in the level");
        return;
    }
    openrac_hit hit{};
    hit.victim = best->slot;
    hit.attacker = attacker;
    hit.mask = 0x10001u;
    hit.damage = damage;
    for (int i = 0; i < 3; ++i) {
        hit.position[i] = best->position[i];
        hit.velocity[i] = 0.0f;
    }
    const bool ok = g_mod->moby_hit(hit);
    char line[240];
    std::snprintf(line, sizeof line,
                  "hit probe: %.0f damage to slot %d (class %d, %.1f away) from the held moby (slot %d, hand %d, mask 0x%X): %s",
                  damage, best->slot, best->oclass, std::sqrt(best_d2), attacker, g_engine->hand(), hit.mask,
                  ok ? "posted" : "refused");
    log(line);
}

void read_menu_requests() {
    if (g_probe_damage > 0.0f) {
        const float damage = g_probe_damage;
        g_probe_damage = 0.0f;
        probe_hit(damage);
    }
    if (g_menu_refill) {
        g_menu_refill = false;
        for (orw::Handle h : g_registry.sorted()) {
            if (g_registry.valid(h) && g_registry.state(h)->owned) g_registry.set_ammo(h, g_registry.max_ammo(h));
        }
        log("refilled every custom weapon");
    }
    if (g_menu_revoke != orw::kNoWeapon) {
        const orw::Handle h = g_menu_revoke;
        g_menu_revoke = orw::kNoWeapon;
        if (g_registry.valid(h) && g_backend->in_hand(h)) {
            log("take away " + g_registry.def(h)->id + ": refused while it is in hand");
        } else if (g_registry.valid(h)) {
            log("take away " + g_registry.def(h)->id + ": " + orw::to_string(g_registry.revoke(h)));
        }
    }
    if (g_menu_buy != orw::kNoWeapon) {
        const orw::Handle h = g_menu_buy;
        g_menu_buy = orw::kNoWeapon;
        if (g_registry.valid(h)) {
            if (g_debug_grant && !g_registry.state(h)->owned) g_registry.grant(h);
            const int bolts = g_mod->has_world() ? g_mod->bolts(0) : 0;
            std::int32_t rounds = 0, cost = 0;
            const orw::Result r = g_registry.buy_ammo(h, bolts, &rounds, &cost);
            if (cost > 0) g_mod->bolts(-cost);
            log("buy ammo for " + g_registry.def(h)->id + " with " + std::to_string(bolts) + " bolts: " +
                std::to_string(rounds) + " rounds for " + std::to_string(cost) + " bolts (" + orw::to_string(r) +
                "), now " + ammo_text(h));
        }
    }
    for (const orw::Handle h : std::exchange(g_menu_xp, {})) {
        if (g_registry.valid(h)) {
            if (g_debug_grant && !g_registry.state(h)->owned) g_registry.grant(h);
            std::uint32_t into = 0, span = 0;
            g_registry.level_progress(h, &into, &span);
            if (span == 0) {
                log(g_registry.def(h)->id + " is at its last level");
            } else {
                const orw::Result r = g_registry.add_xp(h, span - into);
                log("test XP for " + g_registry.def(h)->id + ": +" + std::to_string(span - into) + " (" +
                    orw::to_string(r) + "), now " + level_text(h));
            }
        }
    }
    if (g_menu_request) {
        g_menu_request = false;
        bind(g_menu_want);
    }
}

// ---- the service for other mods (phase 4c, include/openrac-weapons/service.h) ----

bool g_fire_held = false;   // pad 0's fire button, as the pad report had it (before any mask)
bool g_fire_was_held = false;

struct Client {
    orw_trigger_fn trigger = nullptr;
    void* user = nullptr;
};
std::vector<Client> g_clients;  // by handle (index handle - 1)

int32_t to_orw(orw::Result r) {
    switch (r) {
    case orw::Result::Ok: return ORW_OK;
    case orw::Result::Closed: return ORW_E_CLOSED;
    case orw::Result::Taken: return ORW_E_DUPLICATE;
    case orw::Result::NoAmmo: return ORW_E_NO_AMMO;
    case orw::Result::Cooldown: return ORW_E_COOLDOWN;
    case orw::Result::NotOwned:
    case orw::Result::NotAvailable: return ORW_E_UNAVAILABLE;
    default: return ORW_E_INVALID;
    }
}

int32_t svc_register(const orw_weapon_desc* given, orw_trigger_fn trigger, void* user, uint32_t* out) {
    // 0.59.0: a whole one, whatever the service.h the mod was built against.
    orw_weapon_desc whole;
    const orw_weapon_desc* d = &whole;
    if (!weapon_desc::read(given, &whole) || d->owner == nullptr || d->id == nullptr || d->name == nullptr) {
        log("service register: a short or empty description");
        return ORW_E_INVALID;
    }
    orw::WeaponDef def;
    def.id = d->id;
    def.name = d->name;
    def.description = d->description ? d->description : "";
    def.presentation = d->look;
    def.max_ammo = d->max_ammo;
    def.starting_ammo = d->starting_ammo;
    def.cooldown_seconds = d->cooldown_seconds;
    if (d->flags & ~(ORW_FLAG_STARTS_OWNED | ORW_FLAG_DRY_FIRE | ORW_FIRE_CUSTOM)) {
        log(std::string("service register ") + d->id + ": unknown flags");
        return ORW_E_INVALID;
    }
    if (d->flags & ORW_FLAG_STARTS_OWNED) def.flags |= orw::kFlagStartsOwned;
    if (d->flags & ORW_FLAG_DRY_FIRE) def.flags |= orw::kFlagDryFire;
    if (d->flags & ORW_FIRE_CUSTOM) def.flags |= orw::kFlagCustomFire;
    if (d->level_count == 1 || d->level_count > ORW_MAX_LEVELS) {
        log(std::string("service register ") + d->id + ": level_count must be 0 or 2.." + std::to_string(ORW_MAX_LEVELS));
        return ORW_E_INVALID;
    }
    if (d->level_count >= 2) {
        def.level_xp.assign(d->level_xp, d->level_xp + d->level_count - 1);
        def.level_max_ammo.assign(d->level_max_ammo, d->level_max_ammo + d->level_count);
    }
    def.xp_scale = d->xp_scale > 0.0f ? d->xp_scale : 1.0f;
    def.ammo_price = d->ammo_price;
    if (d->price > 0) def.price = d->price;
    def.vendor_planet = d->vendor_planet > 0 ? d->vendor_planet : 0;
    def.at_gadgetron = d->vendor == ORW_VENDOR_GADGETRON || d->vendor == ORW_VENDOR_BOTH;
    def.at_megacorp = d->vendor != ORW_VENDOR_GADGETRON;
    if (d->vendor < ORW_VENDOR_MEGACORP || d->vendor > ORW_VENDOR_BOTH)
        log(std::string("service register ") + d->id + ": vendor " + std::to_string(d->vendor) + " unknown, sold at the normal vendors");
    if (d->pickup_ammo > 0) def.pickup_ammo = d->pickup_ammo;
    // 0.68.0: not worth refusing the weapon for: one that can't be used counts as none.
    if (d->page_group && *d->page_group) {
        def.page_group = d->page_group;
        if (!orw::valid_page_group(def.page_group)) {
            log(std::string("service register ") + d->id + ": page_group ignored (up to " +
                std::to_string(orw::kMaxPageGroup) + " printable ASCII characters)");
            def.page_group.clear();
        }
    }
    const std::string model_game = d->model_game ? d->model_game : "";
    if (d->model_source && *d->model_source) {
        def.model = prepare_model(*g_mod, d->owner, model_game, d->model_source);
        if (!def.model.empty() && g_model_centre_ok) {
            for (int i = 0; i < 3; ++i) def.menu_model_centre[i] = g_model_centre[i];
            def.menu_model_size = g_model_centre[3];
        }
        log(std::string("model of ") + d->id + ": " + (def.model.empty() ? "none: " : def.model + " ") + g_model_status);
    }
    def.model_scale = d->model_scale > 0.0f ? d->model_scale : 1.0f;
    for (int i = 0; i < 3; ++i) {
        def.model_offset[i] = d->model_offset[i];
        def.model_rotation[i] = d->model_rotation[i];
    }
    // 0.60.0: a name for each level.
    for (uint32_t i = 0; i < d->level_count; ++i) def.level_name.push_back(d->level_name[i] ? d->level_name[i] : "");
    // 0.59.0: a model for each level; one that is missing leaves that level with the weapon's.
    for (uint32_t i = 0; i < d->level_count; ++i) {
        const char* const source = d->level_model_source[i];
        def.level_model.push_back(source && *source ? prepare_model(*g_mod, d->owner, model_game, source) : "");
        def.level_model_scale.push_back(!def.level_model.back().empty() && d->level_model_scale[i] > 0.0f ? d->level_model_scale[i] : 1.0f);
        if (source && *source) {
            log(std::string("model of ") + d->id + " at level " + std::to_string(i + 1) + ": " +
                (def.level_model.back().empty() ? "none: " : def.level_model.back() + " ") + g_model_status);
        }
    }
    // A model for menus only.
    {
        if (d->menu_model_source && *d->menu_model_source) {
            def.menu_model = prepare_model(*g_mod, d->owner, d->menu_model_game ? d->menu_model_game : "", d->menu_model_source);
            if (!def.menu_model.empty() && g_model_centre_ok) {
                for (int i = 0; i < 3; ++i) def.menu_model_centre[i] = g_model_centre[i];
                def.menu_model_size = g_model_centre[3];
            }
            log(std::string("menu model of ") + d->id + ": " +
                (def.menu_model.empty() ? "none: " : def.menu_model + " ") + g_model_status);
        }
        def.menu_model_scale = d->menu_model_scale > 0.0f ? d->menu_model_scale : 1.0f;
        for (int i = 0; i < 3; ++i) {
            def.menu_model_offset[i] = d->menu_model_offset[i];
            def.menu_model_rotation[i] = d->menu_model_rotation[i];
        }
    }
    if (!def.model.empty() && def.menu_model.empty()) {
        def.menu_model = def.model;
        def.menu_model_scale = def.model_scale;
        for (int i = 0; i < 3; ++i) def.menu_model_rotation[i] = def.model_rotation[i];
    }
    if (!r2::ProxyBackend::valid_presentations(def)) {
        log(std::string("service register ") + d->id + ": a look this backend cannot show");
        return ORW_E_INVALID;
    }
    orw::Handle h = orw::kNoWeapon;
    const orw::Result r = g_registry.register_weapon(d->owner, def, &h);
    log(std::string("register ") + d->id + " (from " + d->owner + (def.flags & orw::kFlagCustomFire ? ", own fire" : "") +
        "): " + orw::to_string(r));
    if (r != orw::Result::Ok) return to_orw(r);
    if (g_clients.size() < h) g_clients.resize(h);
    g_clients[h - 1] = Client{trigger, user};
    if (d->menu_picture && *d->menu_picture)
        load_picture(h, d->owner, d->menu_picture);
    for (uint32_t i = 0; i < d->level_count; ++i) {
        const char* const picture = d->level_menu_picture[i];
        if (picture && *picture) g_level_pictures[{h, i + 1}] = picture;
    }
    if (d->icon_picture && *d->icon_picture) load_icon(h, d->owner, d->icon_picture);
    if (g_weapon_c == orw::kNoWeapon) g_weapon_c = h;
    if (out) *out = h;
    return ORW_OK;
}

int32_t svc_shoot(uint32_t weapon) {
    if (!g_registry.valid(weapon)) return ORW_E_INVALID;
    if (!g_backend->in_hand(weapon)) return ORW_E_NOT_IN_HAND;
    return to_orw(g_backend->custom_shot(g_registry, weapon));
}

int32_t svc_post_hit_ex(uint32_t weapon, const orw_hit* in) {
    if (!g_registry.valid(weapon) || in == nullptr || in->size < sizeof(orw_hit) || in->victim < 0 ||
        !(in->damage >= 0.0f))
        return ORW_E_INVALID;
    if (!g_registry.state(weapon)->owned) return ORW_E_UNAVAILABLE;
    openrac_hit hit{};
    hit.victim = in->victim;
    hit.attacker = in->attacker;
    hit.mask = in->mask;
    hit.damage = in->damage;
    for (int i = 0; i < 3; ++i) {
        hit.position[i] = in->position[i];
        hit.velocity[i] = in->velocity[i];
    }
    if (hit.attacker < 0) {
        // The hero's held moby (the hidden look under a model): the game counts its hits as the
        // item in hand (docs/13).
        const std::uint32_t held = g_engine->held_moby();
        hit.attacker = held != 0 ? g_mod->moby_slot_of(held) : -1;
        if (hit.attacker < 0) return ORW_E_UNAVAILABLE;
    }
    if (!g_mod->moby_hit(hit)) return ORW_E_UNAVAILABLE;
    // 0.58.0: the kill is this weapon's, even after a switch (ProxyBackend::note_hit).
    g_backend->note_hit(weapon, hit.victim);
    return ORW_OK;
}

int32_t svc_post_hit(uint32_t weapon, int32_t victim, float damage, const float position[3], const float velocity[3]) {
    orw_hit hit{};
    hit.size = sizeof hit;
    hit.victim = victim;
    hit.attacker = -1;
    hit.mask = 0x10001u;
    hit.damage = damage;
    for (int i = 0; i < 3; ++i) {
        hit.position[i] = position ? position[i] : 0.0f;
        hit.velocity[i] = velocity ? velocity[i] : 0.0f;
    }
    return svc_post_hit_ex(weapon, &hit);
}

int32_t svc_model_frame(uint32_t weapon, float out[16]) {
    if (!g_registry.valid(weapon) || out == nullptr) return ORW_E_INVALID;
    return g_backend->model_frame(weapon, out) ? ORW_OK : ORW_E_UNAVAILABLE;
}

int32_t svc_info(uint32_t weapon, orw_weapon_info* out) {
    if (!g_registry.valid(weapon) || out == nullptr || out->size < sizeof(orw_weapon_info)) return ORW_E_INVALID;
    const orw::WeaponState* st = g_registry.state(weapon);
    out->owned = st->owned;
    out->in_hand = g_backend->in_hand(weapon);
    out->ammo = st->ammo;
    out->max_ammo = g_registry.max_ammo(weapon);
    out->xp = st->xp;
    out->level = st->level;
    return ORW_OK;
}

// 0.63.0: for a mod that draws the game's menus its own way (Native+).
int32_t svc_level_info(uint32_t weapon, orw_level_info* out) {
    if (!g_registry.valid(weapon) || out == nullptr || out->size < sizeof(orw_level_info)) return ORW_E_INVALID;
    out->level = g_registry.state(weapon)->level;
    out->level_count = g_registry.level_count(weapon);
    g_registry.level_progress(weapon, &out->xp_into, &out->xp_span);
    return ORW_OK;
}

int32_t svc_menu_page(orw_menu_page* given) {
    // 0.68.0: the one before `group` is taken too, and gets everything up to there.
    if (given == nullptr || given->size < offsetof(orw_menu_page, group)) return ORW_E_INVALID;
    if (!g_pages || !g_verified) return ORW_E_UNAVAILABLE;
    orw_menu_page page{};
    orw_menu_page* const out = &page;
    out->size = given->size;
    std::lock_guard<std::mutex> g(g_pages->lock);
    const auto& s = g_pages->snap;
    out->screen = !s.weapons ? ORW_SCREEN_NONE : s.editor ? ORW_SCREEN_QUICK_SELECT : ORW_SCREEN_WEAPONS;
    out->page = static_cast<std::uint32_t>(s.page);
    out->page_count = static_cast<std::uint32_t>(s.pages);
    for (int i = 0; s.page2 && i < ORW_PAGE_CELLS; ++i) out->weapon[i] = g_pages->cell[static_cast<std::size_t>(i)];
    std::snprintf(out->prev_label, sizeof out->prev_label, "%s", s.prev.c_str());
    std::snprintf(out->next_label, sizeof out->next_label, "%s", s.next.c_str());
    std::snprintf(out->group, sizeof out->group, "%s", s.group.c_str());
    std::memcpy(static_cast<void*>(given), out, std::min<std::size_t>(given->size, sizeof page));
    return ORW_OK;
}

int32_t svc_claim_page_label(int32_t on) {
    if (!g_pages) return ORW_E_UNAVAILABLE;
    if (g_pages->label_claimed.exchange(on != 0) != (on != 0))
        log(std::string("page line ") + (on ? "drawn by another mod" : "drawn here again"));
    return ORW_OK;
}

int32_t svc_grant_and_equip(uint32_t weapon) {
    if (!g_registry.valid(weapon)) return ORW_E_INVALID;
    if (!g_verified) return ORW_E_UNAVAILABLE;
    if (!g_registry.state(weapon)->owned) {
        const orw::Result g = g_registry.grant(weapon);
        log("grant " + g_registry.def(weapon)->id + " (asked by its mod): " + orw::to_string(g));
    }
    // As the menu's rows: carried out at the next tick.
    g_menu_want = weapon;
    g_menu_request = true;
    return ORW_OK;
}

int32_t svc_set_model_placement(uint32_t weapon, float scale, const float offset[3], const float rotation[3]) {
    if (!g_registry.valid(weapon) || offset == nullptr || rotation == nullptr) return ORW_E_INVALID;
    return to_orw(g_registry.set_model_placement(weapon, scale > 0.0f ? scale : 1.0f, offset, rotation));
}

int32_t svc_model_animate(uint32_t weapon, int32_t clip, float seconds, int32_t loop) {
    if (!g_registry.valid(weapon) || clip < -1 || !(seconds >= 0.0f)) return ORW_E_INVALID;
    return g_backend->model_animate(weapon, clip, seconds, loop != 0) ? ORW_OK : ORW_E_UNAVAILABLE;
}

int32_t svc_set_icon_pixels(uint32_t weapon, const uint8_t* rgba, int32_t width, int32_t height) {
    if (!g_registry.valid(weapon) || rgba == nullptr || width < 1 || height < 1 || width > 4096 || height > 4096)
        return ORW_E_INVALID;
    return set_icon_rgba(weapon, rgba, width, height) ? ORW_OK : ORW_E_INVALID;
}

// 0.22.0: the catalog and the last calls before v1 was declared stable.
uint32_t svc_count() { return static_cast<uint32_t>(g_registry.size()); }

int32_t svc_describe(uint32_t weapon, orw_catalog_entry* out) {
    if (!g_registry.valid(weapon) || out == nullptr || out->size < sizeof(orw_catalog_entry)) return ORW_E_INVALID;
    const orw::WeaponDef* d = g_registry.def(weapon);
    const orw::WeaponState* st = g_registry.state(weapon);
    out->weapon = weapon;
    out->id = d->id.c_str();
    out->name = g_registry.name(weapon).c_str();
    out->description = d->description.c_str();
    out->icon = g_backend ? g_backend->icon_of(g_registry, weapon) : 0;
    out->item = orw::rac2::ProxyBackend::kProxyId;
    out->owned = st->owned ? 1 : 0;
    out->available = st->owned && st->available ? 1 : 0;
    out->in_hand = g_backend && g_backend->in_hand(weapon) ? 1 : 0;
    return ORW_OK;
}

int32_t svc_find(const char* id, uint32_t* out) {
    if (id == nullptr || out == nullptr) return ORW_E_INVALID;
    const orw::Handle h = g_registry.find(id);
    if (h == orw::kNoWeapon) return ORW_E_INVALID;
    *out = h;
    return ORW_OK;
}

int32_t svc_equip(uint32_t weapon) {
    if (!g_registry.valid(weapon)) return ORW_E_INVALID;
    if (!g_verified || !g_registry.state(weapon)->owned || !g_registry.state(weapon)->available) return ORW_E_UNAVAILABLE;
    g_menu_want = weapon;  // as the menu's rows: carried out at the next tick
    g_menu_request = true;
    return ORW_OK;
}

int32_t svc_grant(uint32_t weapon) {
    if (!g_registry.valid(weapon)) return ORW_E_INVALID;
    if (!g_verified) return ORW_E_UNAVAILABLE;
    if (g_registry.state(weapon)->owned) return ORW_OK;
    const orw::Result g = g_registry.grant(weapon);
    log("grant " + g_registry.def(weapon)->id + " (asked by a mod): " + orw::to_string(g));
    return to_orw(g);
}

int32_t svc_add_ammo(uint32_t weapon, int32_t amount, int32_t* leftover) {
    if (!g_registry.valid(weapon)) return ORW_E_INVALID;
    std::int32_t left = 0;
    const int32_t r = to_orw(g_registry.add_ammo(weapon, amount, &left));
    if (leftover) *leftover = left;
    return r;
}

// 0.70.0: experience that is not a kill's, as it is. The level-up is logged where the registry is observed.
int32_t svc_add_xp(uint32_t weapon, uint32_t amount) {
    if (!g_registry.valid(weapon)) return ORW_E_INVALID;
    return to_orw(g_registry.add_xp(weapon, amount));
}

// 0.53.0 (B1): quick select slots for a wheel with more pages (EQS).
int32_t svc_slot_weapon(int32_t slot, uint32_t* out) {
    if (out == nullptr || slot < 0 || slot >= 8) return ORW_E_INVALID;
    if (!g_verified || !g_backend) return ORW_E_UNAVAILABLE;
    *out = g_backend->quick_weapon(slot);
    return ORW_OK;
}

int32_t svc_set_slot_weapon(int32_t slot, uint32_t weapon) {
    if (slot < 0 || slot >= 8 || (weapon != 0 && !g_registry.valid(weapon))) return ORW_E_INVALID;
    if (!g_verified || !g_backend) return ORW_E_UNAVAILABLE;
    return to_orw(g_backend->set_slot_weapon(g_registry, slot, weapon));
}

int32_t svc_claim_quick_select(int32_t on) {
    if (!g_backend) return ORW_E_UNAVAILABLE;
    if (g_backend->quick_claimed() != (on != 0))
        log(std::string("quick select ") + (on ? "claimed by another mod: it places custom weapons" : "claim released"));
    g_backend->set_quick_claimed(on != 0);
    return ORW_OK;
}

orw_service_v1 make_service() {
    orw_service_v1 s{};
    s.size = sizeof s;
    s.register_weapon = svc_register;
    s.shoot = svc_shoot;
    s.post_hit = svc_post_hit;
    s.post_hit_ex = svc_post_hit_ex;  // 0.58.0
    s.model_frame = svc_model_frame;
    s.info = svc_info;
    s.grant_and_equip = svc_grant_and_equip;
    s.set_model_placement = svc_set_model_placement;
    s.model_animate = svc_model_animate;
    s.set_icon_pixels = svc_set_icon_pixels;
    s.count = svc_count;
    s.describe = svc_describe;
    s.find = svc_find;
    s.equip = svc_equip;
    s.grant = svc_grant;
    s.add_ammo = svc_add_ammo;
    s.slot_weapon = svc_slot_weapon;
    s.set_slot_weapon = svc_set_slot_weapon;
    s.claim_quick_select = svc_claim_quick_select;
    s.level_info = svc_level_info;  // 0.63.0
    s.menu_page = svc_menu_page;
    s.claim_page_label = svc_claim_page_label;
    s.add_xp = svc_add_xp;  // 0.70.0
    return s;
}

// Each tick: the fire button to the trigger of a custom-fire weapon in hand.
void run_triggers() {
    const bool held = g_fire_held;
    const bool pressed = held && !g_fire_was_held;
    g_fire_was_held = held;
    const orw::Handle h = g_registry.active();
    if (h == orw::kNoWeapon || h > g_clients.size() || !g_clients[h - 1].trigger) return;
    if (!(g_registry.def(h)->flags & orw::kFlagCustomFire) || !g_backend->in_hand(h)) return;
    const orw::WeaponState* st = g_registry.state(h);
    orw_trigger t{};
    t.size = sizeof t;
    t.weapon = h;
    t.held = held;
    t.pressed = pressed;
    t.ammo = st->ammo;
    t.level = st->level;
    t.ready = g_registry.can_fire(h) == orw::Result::Ok;
    t.tick_seconds = g_disc->tick_seconds;
    g_clients[h - 1].trigger(g_clients[h - 1].user, &t);
}

// Where page 2's icons go over the Weapons grid (settings, live: phase 5 step 5b calibration).
void read_page_settings() {
    if (!g_pages) return;
    // 0.57.0: the calibration nudges and the probes' settings are gone (their measured defaults).
    g_pages->off_x = 0.0f;
    g_pages->off_y = 0.0f;
    g_pages->size = 28.0f;
    g_pages->text_x = 0.0f;
    g_pages->text_y = 0.0f;
    g_pages->editor_x = 0.0f;
    g_pages->editor_y = 0.0f;
    g_pages->probe_cells33 = false;
    g_pages->native = true;  // 0.35.0: page 2 drawn by the game
    g_pages->name_levels = g_mod->setting<bool>("name_levels");  // 0.63.0
    g_pages->prev_keys.read(g_mod->setting<std::string>("page_prev_key"), "L2");  // 0.53.2
    g_pages->next_keys.read(g_mod->setting<std::string>("page_next_key"), "R2");
    g_wheel_name_x = 0.0f;
    g_wheel_name_y = 0.0f;
}

// 0.44.0: the ring's (Quick Select editor) and wheel's colours for a custom slot. Both colour a
// slot's icon by its item's row version (shop_choose_item_colors: g_item_level_colors[row +0x04]),
// and every custom slot is item 33, so all took the bound weapon's look's colour (0.20.0 drew
// them all in the base colour instead). Here the game's own Item_Colors runs again with row 33's
// version byte set to the slot's weapon's look version, as the Weapons screen's page 2 does per
// cell, so a custom weapon has the same colour on every screen. The slot is the one XP bar the
// game hid for the call (docs/20); not on the Weapons screen (its grid has no slots).
// 0.45.0: and its XP bar. Right after this call the ring and the wheel set the slot's bar full,
// then, if the row exists (+0x00), take its max from row +0x6C and its value from xp[item] >> 5
// (0033F030-menu-g8.c, 0034CEA0-menu-g8.c). So for the slot's draw row 33 exists, +0x6C is the
// weapon's span to its next level (0 at the top: the bar stays full, as for a maxed weapon) and
// xp[33] its progress; all three are put back at the next Item_Colors call and each tick.
struct SlotSwap {
    bool on = false;
    std::uint32_t exists = 0, step = 0;
    std::int32_t xp = 0;
};
SlotSwap g_slot_swap;
void slot_unswap() {
    if (!g_slot_swap.on) return;
    g_slot_swap.on = false;
    if (!g_backend || !g_backend->ready()) return;
    g_backend->set_proxy_row_u32(0x00, g_slot_swap.exists);
    g_backend->set_proxy_row_u32(0x6C, g_slot_swap.step);
    g_backend->set_proxy_xp(g_slot_swap.xp);
}
void slot_colors(std::int32_t item, const std::function<void()>& recolour) {
    if (item != 33 || !r2::ui_on(r2::kUiWheel) || !g_backend || !g_backend->ready()) return;
    static bool first = true;  // 0.54.1
    if (first) {
        first = false;
        log("Item_Colors(33) seen (hidden bar " + std::to_string(menu_pages::Pages::hidden_bar(*g_mod)) + ")");
    }
    menu_pages::Pages::Screen screen = menu_pages::Pages::kNone;
    std::uint32_t menu = 0;
    if (menu_pages::Pages::find_grid(*g_mod, &screen, &menu) != 0 && screen == menu_pages::Pages::kWeapons) return;
    const int bar = menu_pages::Pages::hidden_bar(*g_mod);
    // 0.54.0: no slot's bar hidden: the HUD's own call for the weapon in hand (UpdateItemStatusHud,
    // 0034CEA0-menu-g8.c, colours the selected icon, then fills its XP bar from row +0x6C and
    // xp[item] >> 5). The game's weapon box then shows the custom weapon's XP like a stock one's.
    orw::Handle h = orw::kNoWeapon;
    if (bar < 0) {
        // 0.54.1: why the HUD's call was skipped, logged when the reason changes.
        static std::string last_why;
        const auto why = [](const std::string& w) {
            if (w == last_why) return;
            last_why = w;
            log("HUD: Item_Colors(33) with no slot bar hidden: " + w);
        };
        if (!g_native_hud) return why("native_hud is off");
        h = g_backend->bound();
        if (h == orw::kNoWeapon) return why("nothing bound");
        if (!g_backend->in_hand(h)) return why(g_registry.def(h)->id + " bound but not in hand (bar " + std::to_string(bar) + ")");
        why(g_registry.def(h)->id + " in hand: XP bar set (bar " + std::to_string(bar) + ")");
    } else {
        h = g_backend->quick_weapon(bar);
    }
    if (h == orw::kNoWeapon || !g_registry.valid(h)) return;
    if (bar < 0) {
        std::uint32_t into = 0, span = 0;
        g_registry.level_progress(h, &into, &span);
        while (span > (1u << 25)) {
            span >>= 1;
            into >>= 1;
        }
        if (!g_slot_swap.on) {
            g_slot_swap.on = true;
            g_slot_swap.exists = g_backend->proxy_row_u32(0x00);
            g_slot_swap.step = g_backend->proxy_row_u32(0x6C);
            g_slot_swap.xp = g_backend->proxy_xp();
        }
        g_backend->set_proxy_row_u32(0x6C, span);
        g_backend->set_proxy_xp(static_cast<std::int32_t>(std::min(into, span) << 5));
        static bool hud_logged = false;
        if (!hud_logged) {
            hud_logged = true;
            log("HUD: the game's weapon box shows " + g_registry.def(h)->id + "'s XP (" + std::to_string(into) + "/" +
                std::to_string(span) + ")");
        }
        return;
    }
    const std::uint32_t word4 = g_backend->proxy_row_u32(0x04);
    const auto version = static_cast<std::uint32_t>(g_backend->look_version(g_registry, h) & 0xFF);
    if ((word4 & 0xFFu) != version) {
        g_backend->set_proxy_row_u32(0x04, (word4 & 0xFFFFFF00u) | version);
        recolour();
        g_backend->set_proxy_row_u32(0x04, word4);
    }
    // The XP bar's inputs, read by the game after this call.
    std::uint32_t into = 0, span = 0;
    g_registry.level_progress(h, &into, &span);
    while (span > (1u << 25)) {  // xp[33] >> 5 must hold `into`
        span >>= 1;
        into >>= 1;
    }
    if (!g_slot_swap.on) {
        g_slot_swap.on = true;
        g_slot_swap.exists = g_backend->proxy_row_u32(0x00);
        g_slot_swap.step = g_backend->proxy_row_u32(0x6C);
        g_slot_swap.xp = g_backend->proxy_xp();
    }
    g_backend->set_proxy_row_u32(0x00, 1);
    g_backend->set_proxy_row_u32(0x6C, span);
    g_backend->set_proxy_xp(static_cast<std::int32_t>(std::min(into, span) << 5));
    static bool logged = false;
    if (!logged) {
        logged = true;
        log("ring/wheel: custom slots get their own weapon's colour and XP bar (slot " + std::to_string(bar) + ": " +
            g_registry.def(h)->id + ", version " + std::to_string(version) + ", XP " + std::to_string(into) + "/" +
            std::to_string(span) + ")");
    }
}

// 0.16.10: the game's own menu sounds, as the Weapons screen plays them (decomp 00345358-pad-g8.c:
// snd_play_from_global_bank(3 cursor, 4 chosen, 5 refused, 0, 0)); func_002E5E58 on NTSC-U v1.01.
// The way glawks/Vendor-Buy-All plays the vendor's sound: a game function by its name.
using MenuSound = int (*)(int, int, int);
MenuSound g_menu_sound = nullptr;
bool g_menu_sound_tried = false;
// ---- 0.19.0: custom weapon names on the quick select wheel ----
// Every custom slot is item 33, whose row is a copy of the bound weapon's look, so the wheel wrote
// the bound weapon's name (e.g. Ultra Mini-Nuke) for any custom slot. The backend hides the game's
// name over a custom slot (wheel_names) and the overlay writes the slot's own weapon's name.
std::mutex g_wheel_lock;
// 0.63.0: the name the wheel shows: with the level behind it (setting name_levels).
std::string menu_name(orw::Handle h) {
    return g_pages && !g_pages->name_levels ? g_registry.name(h) : g_registry.name_with_level(h);
}
std::string g_wheel_name;  // what the overlay writes now ("" none)
std::string g_wheel_ammo;  // its ammo, "a/b" ("" none or endless)
bool g_wheel_logged = false;

// 0.19.2: the slot the open wheel points at. The wheel is HUD element 3 (g_hud_elements, relocated
// 0x255330 on NTSC-U v1.01, 0x90 bytes each; EQS rac2.cpp native_wheel_visible): shown while its
// fade (+0x70) is 1..8, pointing at slot +0x74 (decomp weapon_wheel_draw). Paused or not.
// (0.19.0 read 0x1B1900, which is only set when the pointer moves, so a reopened wheel was missed.)
int wheel_hover(bool* open = nullptr) {
    if (open) *open = false;
    if (!r2::ui_on(r2::kUiWheel) || g_mod->loaded_level() < 0) return -1;
    const auto mem = g_mod->memory();
    const std::uint32_t slot = g_mod->relocate(r2::ui().hud_elements) + 3 * 0x90;
    if (slot < 0x100000) return -1;
    const bool shown = (mem.read<std::uint32_t>(slot + 0x04) & 0x20u) && (mem.read<std::uint32_t>(slot + 0x24) & 0x20u) &&
                       mem.read<std::uint32_t>(slot + 0x20) == 0 && mem.read<std::uint32_t>(slot + 0x18) != 0 &&
                       mem.read<std::uint32_t>(slot + 0x18) == mem.read<std::uint32_t>(slot + 0x38);
    const int fade = mem.read<std::uint8_t>(slot + 0x70);
    // 0.20.1: the wheel is still drawn while it fades out after a choice, when the record's flags
    // already say closed: once open, it counts as open until the fade reaches 0 (the icons flashed
    // the bound look's colour as the wheel closed).
    static bool was_open = false;
    if (!shown) was_open = was_open && fade > 0 && fade <= 8;
    else was_open = fade > 0 && fade <= 8;
    if (open) *open = was_open;
    if (!shown || fade <= 0 || fade > 8) return -1;
    const int s = mem.read<std::int32_t>(slot + 0x74);
    return s >= 0 && s < 8 ? s : -1;
}

// 0.48.0: the game writes the hovered custom slot's name and ammo itself (weapon_wheel_draw):
// the name through GetLocalizedString of row 33's +0x48 (the Text_ById hook answers with the
// slot's weapon's name), the ammo from ammo[33] and row 33's +0x8E, only for a row that is active
// (+0x00) and uses ammo (+0x88). So while the wheel points at a custom slot, row 33 is active and
// holds that weapon's ammo; all of it is put back at the start of the next tick, before the
// backend's own tick (a choice made as the wheel closes rebinds row 33 there).
bool g_wheel_native = false;               // setting wheel_native_text, wheel group on
orw::Handle g_wheel_text_h = orw::kNoWeapon;  // the hovered custom slot's weapon (native text)
struct WheelSwap {
    bool on = false;
    std::uint32_t exists = 0, w88 = 0, w8c = 0;
    std::int32_t ammo = 0;
};
WheelSwap g_wheel_swap;
void wheel_unswap() {
    if (!g_wheel_swap.on) return;
    g_wheel_swap.on = false;
    if (!g_backend || !g_backend->ready()) return;
    g_backend->set_proxy_row_u32(0x00, g_wheel_swap.exists);
    g_backend->set_proxy_row_u32(0x88, g_wheel_swap.w88);
    g_backend->set_proxy_row_u32(0x8C, g_wheel_swap.w8c);
    g_backend->set_proxy_ammo(g_wheel_swap.ammo);
}
// 0.54.2: the game's weapon box (UpdateItemStatusHud) is drawn only when the item in hand's row
// exists (+0x00, read before any hook runs), and row 33 is kept at 0 so the proxy stays out of the
// vendor and the menus. While a custom weapon is in hand in play, +0x00 is 1 from the end of each
// tick to the start of the next (the game's own tick runs between), as the wheel's name does;
// the vendor's list build and a level load put it back first.
struct HudSwap {
    bool on = false;
    std::uint32_t exists = 0;
};
HudSwap g_hud_swap;
void hud_unswap() {
    if (!g_hud_swap.on) return;
    g_hud_swap.on = false;
    if (g_backend && g_backend->ready()) g_backend->set_proxy_row_u32(0x00, g_hud_swap.exists);
}
void hud_swap(bool playing) {
    if (!g_native_hud || !playing || !g_backend || !g_backend->ready() || g_hud_swap.on) return;
    const orw::Handle h = g_backend->bound();
    if (h == orw::kNoWeapon || !g_backend->in_hand(h)) return;
    const std::uint32_t exists = g_backend->proxy_row_u32(0x00);
    if (exists != 0) return;
    g_hud_swap.on = true;
    g_hud_swap.exists = exists;
    g_backend->set_proxy_row_u32(0x00, 1);
    static bool logged = false;
    if (!logged) {
        logged = true;
        log("HUD: row 33 shown as existing while " + g_registry.def(h)->id + " is in hand, for the game's weapon box");
    }
}

void wheel_swap(orw::Handle h) {
    g_wheel_swap.on = true;
    g_wheel_swap.exists = g_backend->proxy_row_u32(0x00);
    g_wheel_swap.w88 = g_backend->proxy_row_u32(0x88);
    g_wheel_swap.w8c = g_backend->proxy_row_u32(0x8C);
    g_wheel_swap.ammo = g_backend->proxy_ammo();
    const int mx = std::max(0, std::min(g_registry.max_ammo(h), 0xFFFF));
    g_backend->set_proxy_row_u32(0x00, 1);
    // +0x88 (u16) non-zero: the game writes "ammo/max"; 0 for a weapon with no ammo.
    g_backend->set_proxy_row_u32(0x88, mx > 0 ? ((g_wheel_swap.w88 & 0xFFFF0000u) | 1u) : (g_wheel_swap.w88 & 0xFFFF0000u));
    g_backend->set_proxy_row_u32(0x8C, (g_wheel_swap.w8c & 0x0000FFFFu) | (static_cast<std::uint32_t>(mx) << 16));
    g_backend->set_proxy_ammo(mx > 0 ? g_registry.state(h)->ammo : 0);
}

// 0.55.4 (docs/27 step 3): a crate pickup for 33 shows "+N <look> ammo" from row 33's message
// ids (+0x38 one round, +0x3A more), copied from the look's row. While a custom weapon is bound
// and the Text_ById hook is in, those ids point at text slots 4 and 5, which the hook answers with
// the look's own message, its name swapped for the weapon's.
bool g_text_hooked = false;
constexpr std::int32_t kPickupTextOne = 0x7F14, kPickupTextMany = 0x7F15;
struct PickupText {
    orw::Handle slots_for = orw::kNoWeapon;  // whose message slots 4/5 hold now
    std::string slots_name;                  // and the name in it: a level can have its own
    std::uint32_t slots_loads = 0xFFFFFFFFu;
};
PickupText g_pickup_text;
std::string pickup_message(orw::Handle h, std::int16_t look_id, std::int16_t name_id,
                           const std::function<std::int32_t(std::int32_t)>& text_of);
// 0.56.0: slots 4/5 hold weapon h's messages (from h's own look row), and row 33's message ids
// point at them. Called each tick for the bound weapon, and at the tick's end for the weapon of
// a custom pickup near the hero (it need not be the one bound).
void pickup_slots_for(orw::Handle h) {
    if (!g_text_hooked || !g_backend || !g_backend->ready() || !g_registry.valid(h)) return;
    if (!g_mod->has_world() || g_mod->loaded_level() < 0) return;
    const std::uint32_t ours = static_cast<std::uint32_t>(kPickupTextOne) | (static_cast<std::uint32_t>(kPickupTextMany) << 16);
    const std::uint32_t loads = g_mod->play_status().loads;
    const std::string& name = g_registry.name(h);
    if (g_pickup_text.slots_for != h || g_pickup_text.slots_name != name || g_pickup_text.slots_loads != loads) {
        using TextById = std::int32_t (*)(std::int32_t);
        static TextById text_fn = g_mod->function<TextById>(r2::ui().fn_text_by_id);
        if (!text_fn) return;  // ids left as the look's
        const auto text_of = [](std::int32_t id) { return text_fn(id); };
        const std::uint32_t w = g_backend->look_row_u32(g_registry, h, 0x38);
        const auto name_id = static_cast<std::int16_t>(g_backend->look_row_u32(g_registry, h, 0x48) & 0xFFFF);
        const std::string one = pickup_message(h, static_cast<std::int16_t>(w & 0xFFFF), name_id, text_of);
        const std::string many = pickup_message(h, static_cast<std::int16_t>(w >> 16), name_id, text_of);
        if (s_vendor.slot_text(*g_mod, 4, one) == 0 || s_vendor.slot_text(*g_mod, 5, many) == 0) return;
        g_pickup_text.slots_for = h;
        g_pickup_text.slots_name = name;
        g_pickup_text.slots_loads = loads;
    }
    if (g_backend->proxy_row_u32(0x38) != ours) g_backend->set_proxy_row_u32(0x38, ours);
}
void tick_pickup_text() {
    if (g_backend && g_backend->ready() && g_backend->bound() != orw::kNoWeapon) pickup_slots_for(g_backend->bound());
}

// 0.56.0 (docs/27 step 2): custom weapons in the crates' drops (ammo_drops.hpp, setting
// ammo_drops). Row 33's cap is raised for a custom pickup near the hero whose weapon is not the
// one bound, from the end of a tick to the start of the next.
ammo_drops::Drops g_drops;
bool g_drops_on = false;
struct CapSwap {
    bool on = false;
    std::uint32_t saved = 0, set = 0;  // row 33's +0x8C word before and as written
};
CapSwap g_cap_swap;
void cap_unswap() {
    if (!g_cap_swap.on) return;
    g_cap_swap.on = false;
    // Only if no bind rewrote the row meanwhile.
    if (g_backend && g_backend->ready() && g_backend->proxy_row_u32(0x8C) == g_cap_swap.set)
        g_backend->set_proxy_row_u32(0x8C, g_cap_swap.saved);
}
void drops_end_of_tick(bool playing) {
    if (!g_drops_on || !playing || !g_backend || !g_backend->ready()) return;
    std::int32_t amount = 1;
    const orw::Handle near = g_drops.near(*g_mod, &amount);
    if (near == orw::kNoWeapon) return;
    pickup_slots_for(near);  // its name in the message
    if (near == g_backend->bound()) return;  // the game's own check, as for a stock pickup
    const std::uint32_t w = g_backend->proxy_row_u32(0x8C);
    const std::int32_t cap = static_cast<std::int32_t>(w >> 16);
    const std::int32_t have = g_backend->proxy_ammo();
    // 0.56.1: room for the whole pickup, not only room to collect it: the game's add clamps to
    // this cap too, so a nearly full weapon in hand cut another weapon's 15 rounds to 1.
    const std::int32_t need = have + std::max(amount, 1);
    if (need <= cap) return;
    const auto raised = static_cast<std::uint32_t>(std::min<std::int32_t>(need, 0xFFFF));
    g_cap_swap.saved = w;
    g_cap_swap.set = (w & 0xFFFFu) | (raised << 16);
    g_cap_swap.on = true;
    g_backend->set_proxy_row_u32(0x8C, g_cap_swap.set);
}
// The pickup message for slot 4 (one round) or 5 (more): the look's own text with its name
// swapped for the weapon's. The game's message box (msg_box_init_localized) looks the id up
// without going through the Text_ById hook (0.55.4 run: an empty box), so the slots are filled
// ahead, each time the bound weapon, its name or its look changes.
std::string pickup_message(orw::Handle h, std::int16_t look_id, std::int16_t name_id,
                           const std::function<std::int32_t(std::int32_t)>& text_of) {
    const auto mem = g_mod->memory();
    auto read = [&](std::int32_t at) {
        std::string t;
        if (at == 0) return t;
        for (std::uint32_t i = 0; i < 95; ++i) {
            const char c = mem.read<char>(static_cast<std::uint32_t>(at) + i);
            if (c == 0) break;
            t += c;
        }
        return t;
    };
    const std::string look_text = read(text_of(look_id));
    std::string text = look_text;
    const std::string look_name = read(text_of(name_id));
    const std::string& name = g_registry.name(h);
    bool swapped = false;
    // 0.55.6: the message can wrap part of the name in colour codes ("Got %d Ultra \x??Mini-Nuke\x??
    // ammo"), so the name is found with those left out; its codes then go around ours.
    auto printable = [](char c) { return static_cast<unsigned char>(c) >= 32 && static_cast<unsigned char>(c) < 127; };
    auto find_span = [&](const std::string& want, std::size_t* b, std::size_t* e) {
        std::string plain;
        std::vector<std::size_t> at;
        for (std::size_t i = 0; i < text.size(); ++i)
            if (printable(text[i])) plain += text[i], at.push_back(i);
        const std::size_t p = plain.find(want);
        if (want.empty() || p == std::string::npos) return false;
        *b = at[p];
        *e = at[p + want.size() - 1] + 1;
        // A closing code right after the name belongs to it.
        while (*e < text.size() && !printable(text[*e])) ++*e;
        return true;
    };
    if (!look_name.empty()) {
        std::string up = look_name, name_up = name;
        for (char& c : up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        for (char& c : name_up) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        std::size_t b = 0, e = 0;
        const bool found = find_span(look_name, &b, &e);
        const bool found_up = !found && find_span(up, &b, &e);
        if (found || found_up) {
            // 0.61.2: what follows the name's last letter ends its colour, and stays after ours. A
            // code inside the name starts it part way: ours is coloured whole then. A code before
            // the name is not in the span, so it stays as it is.
            std::size_t last = e;
            while (last > b && !printable(text[last - 1])) --last;
            const std::string after = text.substr(last, e - last);
            std::string before;
            for (std::size_t i = b; i < last && before.empty(); ++i)
                if (!printable(text[i])) before += text[i];
            std::string n;  // the message is a printf format: a '%' in the name is doubled
            for (char c : found ? name : name_up) n += c == '%' ? std::string("%%") : std::string(1, c);
            text.replace(b, e - b, before + n + after);
            swapped = true;
        }
    }
    static std::set<std::string> logged;  // once per weapon, name and text
    if (logged.insert(std::to_string(h) + "/" + name + "/" + std::to_string(look_id)).second)
        log("pickup message " + std::to_string(look_id) + ": \"" + look_text + "\" (look name \"" + look_name + "\") -> \"" +
        text + "\"" + (swapped ? "" : " (name not found: look's text kept)"));
    return text;
}

void tick_wheel_names() {
    bool open = false;
    const int hover = wheel_hover(&open);
    const orw::Handle h = g_backend->wheel_names(g_registry, open, hover, !g_wheel_native);
    if (g_wheel_native) {
        if (h != g_wheel_text_h && h != orw::kNoWeapon)
            log("wheel over " + g_registry.def(h)->id + ": name and ammo written by the game");
        g_wheel_text_h = h;
        if (h != orw::kNoWeapon) wheel_swap(h);
        std::lock_guard<std::mutex> g(g_wheel_lock);
        g_wheel_name.clear();
        g_wheel_ammo.clear();
        return;
    }
    if (h != orw::kNoWeapon && !g_wheel_logged) {
        g_wheel_logged = true;
        // What the game writes for a text id it does not have (decomp GetLocalizedString:
        // &g_misc_data_block, D_001A8D28): its first bytes, to check it is empty.
        const auto mem = g_mod->memory();
        const std::uint32_t at = g_mod->relocate(r2::ui().no_text);
        char b[64];
        std::snprintf(b, sizeof b, "no-name text bytes: %02x %02x %02x %02x", mem.read<std::uint8_t>(at),
                      mem.read<std::uint8_t>(at + 1), mem.read<std::uint8_t>(at + 2), mem.read<std::uint8_t>(at + 3));
        log(b);
    }
    std::lock_guard<std::mutex> g(g_wheel_lock);
    g_wheel_name = h != orw::kNoWeapon ? menu_name(h) : std::string();
    g_wheel_ammo.clear();
    if (h != orw::kNoWeapon && g_registry.max_ammo(h) > 0)
        g_wheel_ammo = std::to_string(g_registry.state(h)->ammo) + "/" + std::to_string(g_registry.max_ammo(h));
}

// The game splits a name at its first '-' (keeping it) or else its first space, onto two lines.
void draw_wheel_name(const openrac_overlay* o) {
    std::string name;
    {
        std::lock_guard<std::mutex> g(g_wheel_lock);
        name = g_wheel_name;
    }
    if (name.empty() || o == nullptr || o->text == nullptr || o->text_width == nullptr) return;
    std::string first = name, second;
    std::size_t cut = name.find('-');
    if (cut != std::string::npos) cut += 1;
    else cut = name.find(' ');
    if (cut != std::string::npos && cut < name.size()) {
        first = name.substr(0, cut);
        second = name.substr(cut);
        while (!second.empty() && second[0] == ' ') second.erase(0, 1);
        while (!first.empty() && first.back() == ' ') first.pop_back();
    }
    // 0.19.1: where the game writes a weapon's name and ammo, from the 18 Dec screenshot (the wheel
    // sits left of the picture's middle: "Lancer" centred at 94, 206; "200/200" at 95, 245).
    const float h = 16.0f, cx = 94.0f + g_wheel_name_x;
    float y = 206.0f + g_wheel_name_y - (second.empty() ? h / 2.0f : h);
    for (const std::string& line : {first, second}) {
        if (line.empty()) continue;
        const float w = o->text_width(o->context, h, line.c_str());
        o->text(o->context, cx - w / 2.0f + 1.0f, y + 1.0f, h, 0x000000C0u, line.c_str());
        o->text(o->context, cx - w / 2.0f, y, h, 0xF0F0F0FFu, line.c_str());
        y += h + 1.0f;
    }
    std::string ammo;
    {
        std::lock_guard<std::mutex> g(g_wheel_lock);
        ammo = g_wheel_ammo;
    }
    if (!ammo.empty()) {
        const float ah = 19.0f, aw = o->text_width(o->context, ah, ammo.c_str());
        const float ax = 95.0f + g_wheel_name_x - aw / 2.0f, ay = 245.0f + g_wheel_name_y - ah / 2.0f;
        o->text(o->context, ax + 1.0f, ay + 1.0f, ah, 0x000000C0u, ammo.c_str());
        o->text(o->context, ax, ay, ah, 0xF0F0F0FFu, ammo.c_str());
    }
}

void play_menu_sound(int sound) {
    if (!g_menu_sound_tried) {
        g_menu_sound_tried = true;
        g_menu_sound = g_mod->function<MenuSound>(r2::ui().fn_menu_sound);
        log(g_menu_sound ? "menu sound found" : "menu sound not found on this disc");
    }
    if (g_menu_sound) g_menu_sound(sound, 0, 0);
}

// 0.66.0: the vendor's own sound as its cursor moves (decomp UpdateShopMenuInput).
void play_vendor_move(std::uint32_t owner) {
    using MobySound = int (*)(int, int, std::int32_t);
    static const MobySound play = g_mod->function<MobySound>(r2::ui().fn_moby_sound);
    if (play && owner != 0) play(1, 17, static_cast<std::int32_t>(owner));
}

void on_tick() {
    cap_unswap();  // 0.56.0: before anything reads row 33's cap
    slot_unswap();
    hud_unswap();    // 0.54.2 (set at the end of the last tick, after the wheel's)
    wheel_unswap();  // 0.48.0
    if (g_vendor_hooked) {
        s_vendor.preview_tune = static_cast<float>(dev_setting<double>("vendor_model_scale", 1.0));
        s_vendor.preview_turn[0] = static_cast<float>(dev_setting<double>("vendor_model_turn_x", 0.0));
        s_vendor.preview_turn[1] = static_cast<float>(dev_setting<double>("vendor_model_turn_y", 0.0));
        s_vendor.preview_turn[2] = static_cast<float>(dev_setting<double>("vendor_model_turn_z", 0.0));
    }
    if (g_vendor_hooked && g_vendor_on && g_backend && g_backend->ready()) {  // 0.66.0
        int keys = 0;
        int shown = 1, count = 1;
        if (g_pages && s_vendor.page_shown(*g_mod, &shown, &count)) {
            if (g_pages->prev_keys.pressed(*g_mod)) keys = -1;
            if (g_pages->next_keys.pressed(*g_mod)) keys = 1;
        }
        s_vendor.turn_pages(*g_mod, keys);
    }
    // 0.27.0: row 33 shows the ammo of a custom ammo entry under the vendor's cursor, else its own.
    if (g_vendor_hooked && g_vendor_on && g_backend && g_backend->ready()) s_vendor.update(*g_mod, g_registry, *g_backend);
    if (!g_registry.closed()) {
        g_registry.close();
        log("registration closed: " + std::to_string(g_registry.size()) + " weapons");
        // 0.42.0: the icon stand-ins' sharp pictures, before any is drawn.
        if (g_icons.standin && g_pages)
            log(std::string("icons: stand-ins' sharp pictures ") + (g_pages->send_sharp(*g_mod) ? "given to the port" : "not taken"));
        // 0.22.0: the catalog, read back through the service's own calls (a check for testers).
        for (uint32_t h = 1; h <= svc_count(); ++h) {
            orw_catalog_entry e{};
            e.size = sizeof e;
            uint32_t found = 0;
            if (svc_describe(h, &e) == ORW_OK && svc_find(e.id, &found) == ORW_OK)
                log("catalog " + std::to_string(h) + ": " + e.id + " \"" + e.name + "\" item " + std::to_string(e.item) +
                    (found == h ? "" : " (find disagrees)"));
        }
    }
    g_registry.tick(g_disc->tick_seconds);
    if (!g_backend->ready()) return;
    read_menu_requests();
    // 0.55.1: ammo the game added to 33 (crate pickups) goes to the bound weapon, before the
    // tick's sync writes the weapon's own count back.
    g_backend->credit_game_ammo(g_registry);
    g_backend->tick(g_registry);
    // 0.11.4: the slots are kept, and the save data set, only while the player is in control. A
    // load from the pause menu empties the slots before the game writes the save again, and the
    // port writes what the mod set last (a restart read 152 bytes with no slots).
    const bool playing = g_mod->play_status().phase == OPENRAC_PLAY_PLAYING;
    g_backend->sync_quick_select(g_registry, playing);
    if (playing) {
        for (const orw::Handle h : g_extra_weapons) {  // 0.65.0: again after a save without them is loaded
            if (!g_extra_for_sale && !g_registry.state(h)->owned) g_registry.grant(h);
            if (g_extra_for_sale && g_extra_take_away && !g_backend->in_hand(h)) g_registry.revoke(h);
        }
        g_extra_take_away = false;
    }
    // 0.41.0 (docs/23): this level's custom icons, in one batch, most wanted first: the weapons
    // in quick select, the one bound, the owned ones, then the rest.
    // 0.43.0 (milestone 6): with stand-in slots, every tick (menus too): the vendor's shown entries
    // come right after quick select and the bound weapon.
    if (g_icons.installed && g_icons.count() > 0) {  // NTSC-U only (set up with the vendor)
        // 0.64.0: with more weapons than slots, the page on screen comes first (in the editor after
        // the ring, which shows with it).
        std::vector<orw::Handle> order;
        if (g_pages) g_pages->shown_weapons(menu_pages::Pages::kWeapons, order);
        for (const std::string& id : g_backend->quick_ids(g_registry))
            if (!id.empty()) order.push_back(g_registry.find(id));
        if (g_pages) g_pages->shown_weapons(menu_pages::Pages::kEditor, order);
        order.push_back(g_backend->bound());
        if (g_vendor_hooked && g_vendor_on) s_vendor.visible(*g_mod, order);
        for (orw::Handle h = 1; h <= g_registry.size(); ++h)
            if (g_registry.state(h)->owned) order.push_back(h);
        for (orw::Handle h = 1; h <= g_registry.size(); ++h) order.push_back(h);
        g_icons.tick(*g_mod, g_mod->play_status().loads, playing, g_mod->loaded_level(), order);
    }
    tick_wheel_names();
    tick_pickup_text();  // 0.55.4
    if (g_drops_on) g_drops.tick(*g_mod, g_registry);  // 0.56.0
    run_triggers();
    make_hud_snapshot();
    if (playing) store_save_data();
    drops_end_of_tick(playing);  // 0.56.0: undone first thing next tick
    hud_swap(playing);  // 0.54.2: last, undone first thing next tick
}

void on_pad(int port, std::uint8_t* report, int size) {
    if (port != 0 || size < 12) return;
    const std::uint16_t buttons = static_cast<std::uint16_t>(report[0] | (report[1] << 8));
    if (g_vendor_hooked) s_vendor.pad(buttons);
    if (g_pages) {
        const std::uint16_t given = g_pages->pad(*g_mod, buttons);
        report[0] = static_cast<std::uint8_t>(given & 0xFF);
        report[1] = static_cast<std::uint8_t>(given >> 8);
    }
    // 0.11.2: only in play. In a menu Circle is the game's (the save screen's answer: 0.11.1 held
    // it up there whenever a custom-fire weapon was in hand, and saving could not be confirmed).
    const bool playing = g_mod->play_status().phase == OPENRAC_PLAY_PLAYING;
    g_fire_held = playing && !(buttons & kPadCircle);

    // Hold fire up while the custom weapon in hand is cooling down or out of ammo.
    if (playing && g_backend->fire_blocked(g_registry)) {
        const std::uint16_t released = buttons | kPadCircle;
        report[0] = static_cast<std::uint8_t>(released & 0xFF);
        report[1] = static_cast<std::uint8_t>(released >> 8);
        report[kCirclePressure] = 0;
    }
}

// ---- the framework's own copy of its save data (0.17.0) ----
//
// The port writes <save>.moddata each time the game writes a save, with whatever the mod set last.
// Loading a save makes the game rewrite it before the mod has set anything, so in a fresh run the
// port deletes the .moddata it has just read: the data is gone at the next restart unless the
// player saves again. The framework therefore keeps a copy of every save's data it loads, in its
// own folder (data_dir()/save-copies), named by a fingerprint of the save's own weapon state
// (owned, XP and mod bits of every item but the proxy), and uses it when a save loads without data.
// A save written again later has other XP or items, so a stale copy does not match it.
constexpr std::uint8_t kCopyMagic[4] = {'O', 'R', 'W', 'C'};
constexpr std::size_t kCopiesKept = 32;

// 0 when the state says nothing (no XP on any item: a new game's), so no copy is made or used.
std::uint64_t save_fingerprint() {
    const auto mem = g_mod->memory();
    std::uint64_t h = 1469598103934665603ull;
    auto mix = [&](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) h = (h ^ ((v >> (8 * i)) & 0xFFu)) * 1099511628211ull;
    };
    bool any_xp = false;
    for (std::uint32_t id = 0; id < 56; ++id) {
        if (id == static_cast<std::uint32_t>(r2::ProxyBackend::kProxyId)) continue;
        const std::int32_t xp = mem.read<std::int32_t>(g_disc->xp + 4 * id);
        if (xp != 0) any_xp = true;
        mix(id);
        mix(mem.read<std::uint8_t>(g_disc->owned + id));
        mix(static_cast<std::uint32_t>(xp));
        mix(mem.read<std::uint8_t>(g_disc->mods + id));
    }
    return any_xp ? h : 0;
}

fs::path copy_path(std::uint64_t fp) {
    const std::string dir = g_mod->data_dir();
    if (dir.empty() || fp == 0) return {};
    char name[32];
    std::snprintf(name, sizeof name, "%016llx.bin", static_cast<unsigned long long>(fp));
    return fs::u8path(dir) / "save-copies" / name;
}

void keep_copy(std::uint64_t fp, const std::vector<std::uint8_t>& data) {
    const fs::path p = copy_path(fp);
    if (p.empty()) return;
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::vector<char> bytes(kCopyMagic, kCopyMagic + 4);
    bytes.insert(bytes.end(), data.begin(), data.end());
    const fs::path tmp = p.string() + ".tmp";
    if (!write_file(tmp, bytes)) {
        log("could not keep a copy of the save's data in " + p.parent_path().u8string());
        return;
    }
    fs::rename(tmp, p, ec);
    if (ec) {
        fs::remove(p, ec);
        fs::rename(tmp, p, ec);
    }
    // Keep the newest kCopiesKept.
    std::vector<std::pair<fs::file_time_type, fs::path>> all;
    for (const auto& e : fs::directory_iterator(p.parent_path(), ec))
        if (e.path().extension() == ".bin") all.emplace_back(e.last_write_time(ec), e.path());
    if (all.size() > kCopiesKept) {
        std::sort(all.begin(), all.end());
        for (std::size_t i = 0; i + kCopiesKept < all.size(); ++i) fs::remove(all[i].second, ec);
    }
}

std::vector<std::uint8_t> read_copy(std::uint64_t fp) {
    const fs::path p = copy_path(fp);
    std::error_code ec;
    if (p.empty() || !fs::exists(p, ec)) return {};
    const std::vector<char> bytes = read_file(p);
    if (bytes.size() <= 4 || !std::equal(kCopyMagic, kCopyMagic + 4, bytes.begin())) return {};
    return std::vector<std::uint8_t>(bytes.begin() + 4, bytes.end());
}

void on_game_changed() {
    g_extra_take_away = true;
    // A save was loaded or a new game started: its sidecar holds this mod's state for it.
    std::vector<std::uint8_t> data = g_mod->save_data();
    const std::uint64_t fp = save_fingerprint();
    char fps[24];
    std::snprintf(fps, sizeof fps, "%016llx", static_cast<unsigned long long>(fp));
    if (!data.empty()) {
        keep_copy(fp, data);
        if (fp) log(std::string("save's data copied (fingerprint ") + fps + ")");
    } else if (fp) {
        data = read_copy(fp);
        if (!data.empty()) {
            g_mod->save_data_set(data);  // so the port writes it beside the save again
            log(std::string("the save came without its .moddata: restored from the framework's copy (") + fps + ")");
        } else {
            log(std::string("no data with the save and no copy for it (fingerprint ") + fps + ")");
        }
    }
    if (data.empty()) {
        g_registry.reset();
        log("new game or a save without custom weapon data: state reset");
    } else {
        const orw::Result r = g_registry.load(data);
        log("custom weapon state loaded from the save (" + std::to_string(data.size()) + " bytes): " +
            orw::to_string(r));
        if (r != orw::Result::Ok) g_registry.reset();
    }
    g_saved_revision = g_registry.revision();
    g_backend->reset();
    std::array<std::string, 8> ids;
    if (!data.empty() && read_quick_trailer(data, ids)) {
        g_backend->restore_quick(ids);
        std::string list;
        for (int i = 0; i < 8; ++i) {
            if (!ids[i].empty()) list += (list.empty() ? "" : ", ") + std::to_string(i) + "=" + ids[i];
        }
        log("quick select slots read from the save: " + (list.empty() ? std::string("none") : list));
    }
    g_saved_quick_revision = g_backend->quick_revision();
}

void load(openrac::Mod& mod) {
    if (mod.game() != "rac2") throw openrac::Error("the Custom Weapon Framework is for Ratchet & Clank: Going Commando");
    g_disc = r2::find_disc(mod.version());
    if (g_disc == nullptr) throw openrac::Error("unknown Going Commando disc: " + std::string(mod.version()));
    g_mod = &mod;
    r2::g_current_disc = g_disc;  // 0.46.0: the menu code's addresses (discs.hpp Disc::Ui)
    // 0.46.0: was NTSC-U v1.01 only; now any disc whose feature groups are on (docs/24: PAL and
    // v2.00 get them group by group once the A2 check has passed there).
    if (r2::ui_on(r2::kUiPages)) {  // 0.47.0: per feature group (docs/24 A3)
        g_pages = std::make_unique<menu_pages::Pages>();
        g_pages->set_item_ammo = [](int id, std::int32_t a) { if (g_backend) g_backend->set_item_ammo(id, a); };
        g_pages->set_item_row_u32 = [](int id, std::uint32_t offset, std::uint32_t v) {
            if (g_backend) g_backend->set_item_row_u32(id, offset, v);
        };
        g_pages->picture_of = [](orw::Handle h) -> const weapon_picture::Picture* {
            const orw::WeaponState* st = g_registry.state(h);
            const std::pair<orw::Handle, std::uint32_t> key{h, st ? st->level : 0};
            if (const auto waiting = g_level_pictures.find(key); waiting != g_level_pictures.end()) {
                const std::string path = waiting->second;
                g_level_pictures.erase(waiting);  // one that can't be read isn't tried again
                load_picture(h, g_registry.owner_mod(h), path, key.second);
            }
            auto it = g_pictures.find(key);
            if (it == g_pictures.end()) it = g_pictures.find({h, 0});
            return it == g_pictures.end() ? nullptr : &it->second;
        };
        g_pages->vendor_page = [](int* page, int* pages, std::string* group) {
            return g_vendor_hooked && g_vendor_on && s_vendor.page_shown(*g_mod, page, pages, group);
        };
        g_pages->slot_text = [](int slot, const std::string& t) { return s_vendor.slot_text(*g_mod, slot, t); };
        // 0.34.0 probe, 0.44.0 native editor page 2: row 33's +0x00 (exists) set while the editor
        // shows page 2, put back after.
        g_pages->mark_exists = [](bool mark) {
            static std::uint32_t saved = 0;
            if (!g_backend || !g_backend->ready()) return;
            if (mark) {
                saved = g_backend->proxy_row_u32(0x00);
                g_backend->set_proxy_row_u32(0x00, 1);
            } else {
                g_backend->set_proxy_row_u32(0x00, saved);
            }
            log(std::string("quick select editor page 2: row 33 exists ") + (mark ? "set (was " + std::to_string(saved) + ")" : "put back to " + std::to_string(saved)));
        };
        g_pages->bind_for_menu = [](orw::Handle h) { if (g_backend) g_backend->bind_for_menu(g_registry, h); };
        g_pages->unbind_menu = [] { if (g_backend) g_backend->unbind_menu(); };
        g_pages->log = [](const std::string& l) { log(l); };
        g_pages->beep = [](int sound) { play_menu_sound(sound); };
    }

    const bool verified = disc_verified(g_disc->version);
    g_verified = verified;
    g_engine = std::make_unique<r2::SdkEngine>(mod, *g_disc, kLogPrefix);
    g_backend = std::make_unique<r2::ProxyBackend>(*g_engine, verified, verified ? "rac2-proxy" : "rac2-off");

    g_developer = mod.setting<bool>("developer");
    if (g_developer) {
        log("developer mode: the test weapons, the developer menu tab and the Developer settings are on");
        register_test_weapons();
        register_extra_weapons(g_mod->setting<int>("extra_test_weapons"), g_mod->setting<bool>("extra_test_weapon_groups"));
        g_extra_for_sale = g_mod->setting<bool>("extra_test_weapons_for_sale");
    }
    g_registry.observe([](orw::Event e, orw::Handle h) {
        if (e != orw::Event::LevelUp) return;
        g_level_up_ticks = 120;
        log(g_registry.def(h)->id + " reached level " + std::to_string(g_registry.state(h)->level) + ": " +
            ammo_text(h));
    });

    g_debug_grant = g_developer;
    g_hud = dev_setting<bool>("hud", false);
    g_native_hud = mod.setting<bool>("native_hud");
    // 0.56.0: custom weapons in the crates' ammo drops.
    g_drops_on = verified && mod.setting<bool>("ammo_drops");
    if (g_drops_on) {
        g_drops.log = [](const std::string& l) { log(l); };
        g_drops.held_moby = [] { return g_engine->held_moby(); };
        g_drops.ammo = [](int i) { return g_backend->item_ammo(i); };
        g_drops.row = [](int i, std::uint32_t o) { return g_backend->item_row_u32(i, o); };
        g_drops.owned = [](int i) {
            return g_mod->memory().read<std::uint8_t>(r2::g_current_disc->owned + static_cast<std::uint32_t>(i)) != 0;
        };
        g_drops.pickup_amount = [](orw::Handle h) {
            const std::int32_t set = g_registry.def(h)->pickup_ammo;
            return set > 0 ? set : std::max<std::int32_t>(1, g_registry.max_ammo(h) / 8);
        };
        g_backend->set_pickup_target([](std::int32_t* amount) { return g_drops.take_collected(*g_mod, amount); });
        log("ammo drops: custom weapons are in the crates' ammo drops");
    }
    apply_hide_mode();
    g_backend->set_quick_select(mod.setting<bool>("quick_select"));
    read_page_settings();
    g_wheel_native = r2::ui_on(r2::kUiWheel);  // 0.48.0: the game writes the wheel's name and ammo
    if (mod.has_settings_set()) {
        mod.on_settings([] {
            g_hud = dev_setting<bool>("hud", false);
            g_native_hud = g_mod->setting<bool>("native_hud");
            apply_hide_mode();
            g_backend->set_quick_select(g_mod->setting<bool>("quick_select"));
            read_page_settings();
        });
    }

    namespace h = openrac::rac2;
    // Taken for its original: the backend equips through it (SdkEngine::equip).
    // The game's own equips (the backend's go straight to the original): phase 5 binds the weapon
    // of the quick select slot first.
    // 0.26.0: custom weapons in the vendor's own list (vendor_native.hpp, docs/19). 0.46.0: on
    // any disc with feature groups on (NTSC-U v1.01 so far; docs/24).
    // 0.47.0 (docs/24 A3): each part only on a disc whose group is on.
    // 0.48.1: its log on every disc (the wheel's name uses its text slots without the vendor group;
    // 0.48.0 on v2.00 threw "bad function call" at the first name).
    s_vendor.log = [](const std::string& l) { log(l); };
    const auto ok = [] { return g_vendor_hooked && g_backend && g_backend->ready() && g_vendor_on; };
    if (r2::ui_on(r2::kUiIcons)) {
        g_icons.log = [](const std::string& l) { log(l); };
        // 0.42.0 (docs/23 milestone 4): stand-in icons, for the probe.
        {
            // 0.67.0 (docs/30): 32 by 32, the size of the game's own icons (16 before); Developer mode
            // can try another.
            const std::string m = dev_setting<std::string>("icon_size", "32");
            g_icons.standin = m == "16" ? 16 : m == "64" ? 64 : 32;
            g_icons.max_slots = 32;  // 0.65.0: a full page and the 8 of the editor's ring
            g_icons.resend_sharp = [] { if (g_pages) g_pages->send_sharp(*g_mod); };
            if (g_pages) g_pages->extra_sharp = [](std::vector<icon_store::Store::SharpPage>& v) { g_icons.sharp_pages(v); };
            if (g_pages) {
                g_pages->icon_handle = [](std::uint32_t key) { return g_icons.handle_of_key(key); };
                g_pages->icon_picture = [](orw::Handle h) { return g_icons.picture_of(h); };
            }
            log("icons: " + (g_icons.standin ? "stand-ins of " + m + " by " + m + " drawn sharp by the port" : std::string("full 32 by 32 pictures")) +
                (g_icons.standin && !g_mod->has_sharp_cells() ? " (this OpenRAC has no sharp_cells: stand-ins show as they are)" : ""));
        }
        g_icons.installed = [](orw::Handle h, std::uint32_t key) {
            if (g_backend) g_backend->set_icon(g_registry, h, key);
        };
    }
    if (r2::ui_on(r2::kUiVendor)) {
        g_vendor_on = g_mod->setting<bool>("vendor_shop");
        g_vendor_hooked = true;
        s_vendor.move_sound = play_vendor_move;
        // 0.30.0: a stock class's mesh middle, from the port's own .glb of it
        // (rac2 data: port/<version>/level_NN/mobys/moby_<class>.glb), found once per class.
        // 0.31.0: and its size (out[3], the box's diagonal).
        s_vendor.native_centre = [](int cls, float out[4]) {
            static std::map<int, std::array<float, 5>> cache;  // [4] = 1 when found
            auto it = cache.find(cls);
            if (it == cache.end()) {
                std::array<float, 5> got{0, 0, 0, 0, 0};
                std::string data;
                std::error_code ec;
                if (g_mod->game_data_dir("rac2", data) > 0) {
                    const fs::path port = fs::u8path(data) / "port" / g_disc->version;
                    const std::string name = "moby_" + std::to_string(cls) + ".glb";
                    for (const auto& level : fs::directory_iterator(port, ec)) {
                        const fs::path glb = level.path() / "mobys" / name;
                        if (!fs::exists(glb, ec)) continue;
                        float c[4];
                        if (glb_centre(read_file(glb), c)) {
                            got = {c[0], c[1], c[2], c[3], 1.0f};
                            log("vendor: stock mesh of class " + std::to_string(cls) + " from " + glb.u8string() +
                                ", middle " + std::to_string(c[0]) + " " + std::to_string(c[1]) + " " + std::to_string(c[2]) +
                                ", size " + std::to_string(c[3]));
                            break;
                        }
                    }
                }
                if (got[4] == 0.0f) log("vendor: no stock mesh found for class " + std::to_string(cls));
                it = cache.emplace(cls, got).first;
            }
            for (int i = 0; i < 4; ++i) out[i] = it->second[i];
            return it->second[4] != 0.0f;
        };
        mod.hook<h::Vendor_BuildList>([ok](auto original, std::int32_t hide) {
            hud_unswap();  // 0.54.2: row 33 must not exist while the vendor lists items
            if (ok()) s_vendor.before_build(g_registry, *g_backend);
            original(hide);
            if (ok()) s_vendor.build(*g_mod, g_registry, *g_backend);
        });
        mod.hook<h::Vendor_Price>([ok](auto original) {
            std::int32_t r = original();
            if (ok()) s_vendor.price(*g_mod, g_registry, &r);
            return r;
        });
        mod.hook<h::Vendor_DrawList>([ok](auto original) {
            if (ok()) {
                s_vendor.update(*g_mod, g_registry, *g_backend);
                s_vendor.draw_begin(*g_mod, g_registry, *g_backend);
            }
            original();
            if (g_backend) s_vendor.draw_end(*g_backend);
        });
        mod.hook<h::Item_VersionColor>([ok](auto original, std::int32_t kind) {
            if (ok()) s_vendor.colour_asked(*g_mod, g_registry, *g_backend);
            return original(kind);
        });
        mod.hook<h::Item_Give>([ok](auto original, std::int32_t id) {
            if (ok() && s_vendor.give(*g_mod, g_registry, id)) return;
            original(id);
        });
    }
    if (r2::ui_on(r2::kUiWheel | r2::kUiPages)) {
        // 0.35.0: Item_Colors: page 2 of the Weapons screen drawn by the game (menu_pages.hpp
        // native_colors, docs/21), and the ring/wheel/HUD slot colours and XP bars.
        {
            mod.hook<h::Item_Colors>([](auto original, std::int32_t item, std::uint32_t a, std::uint32_t b, std::uint32_t c) {
                slot_unswap();  // 0.45.0: the last slot's XP bar inputs back
                original(item, a, b, c);
                if (item == 33 && g_backend && g_backend->ready()) {
                    if (g_pages) g_pages->native_colors(*g_mod, g_registry, *g_backend, [&] { original(item, a, b, c); });
                    slot_colors(item, [&] { original(item, a, b, c); });
                }
            });
        }
    }
    if (r2::ui_on(r2::kUiWheel | r2::kUiVendor | r2::kUiPages)) {
        g_text_hooked = true;
        mod.hook<h::Text_ById>([ok](auto original, std::int32_t id) {
            const std::int32_t r = original(id);
            if (!g_backend || !g_backend->ready()) return r;
            // 0.48.0: the wheel's name for a custom slot (row 33's name id, u16 at +0x48).
            if (g_wheel_native && g_wheel_text_h != orw::kNoWeapon && g_registry.valid(g_wheel_text_h) &&
                id == static_cast<std::int16_t>(g_backend->proxy_row_u32(0x48) & 0xFFFF)) {
                const std::int32_t at = s_vendor.slot_text(*g_mod, 3, menu_name(g_wheel_text_h));
                if (at != 0) return at;
            }
            const std::int32_t v = ok() ? s_vendor.text(*g_mod, g_registry, *g_backend, id, r) : r;
            return g_pages && v == r ? g_pages->text(g_registry, *g_backend, id, r) : v;
        });
    }
    mod.hook<h::Item_Equip>([](auto original, std::int32_t id) {
        // 0.66.1: a weapon just bought at the vendor. Row 33 may be another custom weapon's, so it goes
        // in hand as one picked on the Weapons screen does: when play resumes.
        if (id == r2::ProxyBackend::kProxyId && g_pages) {
            if (const orw::Handle h = s_vendor.take_bought(); h != orw::kNoWeapon) {
                g_pages->pick = h;
                log("vendor: " + g_registry.def(h)->id + " goes in hand when play resumes");
                return 0;
            }
        }
        if (g_backend && g_backend->ready() && !g_backend->on_game_equip(g_registry, id)) return 0;
        return original(id);
    });
    mod.hook<h::Weapon_TakeAmmo>([](auto original, std::int32_t item, std::int32_t amount) {
        g_backend->before_take_ammo(g_registry, item);
        const std::int32_t result = original(item, amount);
        g_backend->after_take_ammo(g_registry, item);
        return result;
    });
    mod.hook<h::Weapon_LevelUp>([](auto original, std::int32_t item) {
        if (g_backend->block_level_up(g_registry, item)) {
            g_engine->log("level-up of " + std::to_string(item) + " blocked (custom weapon in hand)");
            return;
        }
        original(item);
    });
    mod.hook<h::Save_Serialize>([](auto original, std::uint32_t output) {
        // The game's save never holds the borrowed id's bytes; the sidecar holds the weapons.
        // 0.11.4: the game calls this many times a second, not only for a save: no log, no store.
        g_backend->before_game_save(g_registry);
        original(output);
        g_backend->after_game_save(g_registry);
    });
    mod.hook<h::Moby_RecordDeath>([](auto original, std::uint32_t moby, std::int32_t a, std::int32_t b) {
        // A kill's experience goes to the custom weapon that made it (docs/07-phase4-plan.md).
        g_backend->before_record_death(moby, moby != 0 ? g_mod->moby_slot_of(moby) : -1);
        original(moby, a, b);
        g_backend->after_record_death(g_registry);
    });
    // The shots in flight, so a bomb that lands after a switch still credits its weapon.
    const bool shots = mod.on_weapon_fire([](void*, const openrac_weapon_shot* shot) {
        const bool has_moby = shot->slot >= 0 && shot->serial != 0 && !(shot->flags & OPENRAC_WEAPON_SHOT_ROUNDS);
        g_backend->shot_fired(g_registry, shot->item, shot->serial, has_moby);
    }) && mod.on_shot_end([](void*, const openrac_shot_end* end) {
        g_backend->shot_ended(g_registry, end->serial, end->item, end->reason);
    });
    if (!shots) log("this OpenRAC tells no shots: a bomb that lands after a switch counts for the real weapon");
    // 0.16.1: one overlay callback a mod (on_overlay_phases replaces on_overlay, and 0.16.0's
    // second registration was itself replaced): the HUD in play, page 2's icons over the menus.
    const auto overlay = [](void*, const openrac_overlay* o) {
        if (o != nullptr && o->size >= offsetof(openrac_overlay, phase) + sizeof o->phase &&
            o->phase == OPENRAC_OVERLAY_MENU) {
            if (g_pages) g_pages->draw(o);
            draw_wheel_name(o);
        } else {
            draw_hud(o);
            draw_wheel_name(o);  // the unpaused wheel is drawn in play
        }
    };
    const bool phased = mod.on_overlay_phases(overlay, nullptr, OPENRAC_OVERLAY_PLAYING | OPENRAC_OVERLAY_MENU);
    if (!phased) log("this OpenRAC draws no overlay over menus: page 2 of the Weapons screen shows no icons");
    if (!phased && !mod.on_overlay(overlay)) {
        log("this OpenRAC has no overlay: the HUD is off (the menu shows ammo and XP)");
    }
    mod.hook<h::Level_Load>([](auto original, std::int32_t a, std::int32_t b) {
        g_hud_swap.on = false;  // 0.54.2: the level's rows are loaded afresh
        const std::int32_t result = original(a, b);
        g_backend->level_loaded();
        return result;
    });

    mod.on_frame([] {
        // 0.68.1: first, so nothing below reads the ammo of a weapon standing in for a drawn cell.
        if (g_pages) g_pages->unswap(*g_mod);
        on_tick();
        // Phase 5 step 5b (0.15.0): page 2 of the Weapons screen, NTSC-U v1.01 only.
        if (g_pages && g_backend->ready()) g_pages->tick(*g_mod, g_registry, *g_backend);
        // 0.46.0 (docs/24 A2): the read-only address check, on a disc whose features are still off
        // (PAL, v2.00) or with the setting disc_check on (NTSC-U v1.01 as the comparison).
        static bool s_check_on = r2::ui().features != r2::kUiAll || dev_setting<bool>("disc_check", false);
        static disc_check::Check s_check;
        if (s_check_on) {
            if (!s_check.log) s_check.log = [](const std::string& l) { log(l); };
            s_check.tick(*g_mod);
        }
    });
    mod.on_pad([](int port, std::uint8_t* report, int size) { on_pad(port, report, size); });
    if (g_developer) make_menu(mod);  // 0.57.0: the developer tab only in developer mode
    // Phase 4c-1: what the game's own hits look like (the Lancer's mask, damage and attacker), to
    // copy rather than guess. on_moby_hit is one mod's, so it is asked for only when turned on.
    if (dev_setting<bool>("log_hits", false)) {
        try {
            mod.on_moby_hit([](void*, const openrac_hit* hit) -> int {
                if (g_hits_logged >= 200 || hit->attacker < 0) return 0;
                const std::uint32_t held = g_engine->held_moby();
                const int held_slot = held != 0 ? g_mod->moby_slot_of(held) : -1;
                ++g_hits_logged;
                char line[220];
                std::snprintf(line, sizeof line,
                              "game hit: victim %d, attacker %d%s, mask 0x%X, damage %.2f, hand %d (%d of 200 logged)",
                              hit->victim, hit->attacker, hit->attacker == held_slot ? " (the held weapon)" : "",
                              hit->mask, hit->damage, g_engine->hand(), g_hits_logged);
                log(line);
                return 0;
            });
            log("game hits are logged (setting log_hits)");
        } catch (const std::exception& e) {
            log(std::string("game hits cannot be logged: ") + e.what());
        }
    }
    if (mod.has_save_data()) {
        mod.on_save_data([] { on_game_changed(); });
    } else {
        log("this OpenRAC keeps no mod save data: custom weapon state lasts until the game closes");
    }
    // Other mods register in their on_mods_loaded, which may run after this mod's: registration
    // closes at the game's first tick instead.
    if (mod.has_services()) {
        static const orw_service_v1 service = make_service();
        log(std::string("service ") + ORW_SERVICE_NAME + " v1: " +
            (mod.provide(ORW_SERVICE_NAME, ORW_SERVICE_VERSION, service) ? "offered" : "refused"));
    } else {
        log("this OpenRAC carries no services between mods: only the test weapons");
    }

    if (verified) {
        log(std::string("Custom Weapon Framework ") + kModVersion + " loaded on " + g_disc->version + ": proxy id " +
            std::to_string(r2::ProxyBackend::kProxyId) +
            (g_developer ? "; developer mode: the test weapons are in OpenRAC's menu, tab Custom weapons" : ""));
    } else {
        log(std::string("Custom Weapon Framework ") + kModVersion + " loaded on " + g_disc->version +
            ": this disc's borrowed id is not verified yet, so custom weapons are off");
    }
}

}  // namespace

OPENRAC_MOD_CPP("custom-weapon-framework", "0.70.0", load)
