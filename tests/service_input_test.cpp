// What a weapon mod hands the framework: a description from any copy of service.h, and models from
// its own folder.
#include "mod/model_files.hpp"
#include "mod/weapon_desc.hpp"

#include <cstdio>
#include <string>

namespace {

int g_failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); \
            ++g_failures; \
        } \
    } while (0)

// The description's layout must not change: these are where released mods put their fields.
#if INTPTR_MAX == INT64_MAX
static_assert(offsetof(orw_weapon_desc, model_game) == 144);
static_assert(offsetof(orw_weapon_desc, menu_picture) == 240);
static_assert(offsetof(orw_weapon_desc, icon_picture) == 248);
static_assert(offsetof(orw_weapon_desc, pickup_ammo) == 256);
static_assert(offsetof(orw_weapon_desc, level_model_source) == 264);
static_assert(offsetof(orw_weapon_desc, level_name) == 264 + ORW_MAX_LEVELS * 12);
static_assert(offsetof(orw_weapon_desc, level_menu_picture) == 264 + ORW_MAX_LEVELS * 20);
static_assert(offsetof(orw_weapon_desc, page_group) == 264 + ORW_MAX_LEVELS * 28);
static_assert(offsetof(orw_weapon_desc, vendor) == 272 + ORW_MAX_LEVELS * 28);
#endif
// So must the service table's: a mod asks for a call by where it is. All of 0.63.0's come before add_xp.
static_assert(offsetof(orw_service_v1, post_hit_ex) == sizeof(void*) * 19);
static_assert(offsetof(orw_service_v1, claim_page_label) == sizeof(void*) * 22);
static_assert(offsetof(orw_service_v1, add_xp) == sizeof(void*) * 23);
static_assert(offsetof(orw_menu_page, group) == 16 + 4 * ORW_PAGE_CELLS + 32);  // all of 0.63.0's

void test_descriptions() {
    orw_weapon_desc given{}, read;
    given.name = "name";
    given.menu_picture = "menu.png";
    given.icon_picture = "icon.png";
    given.pickup_ammo = 7;
    given.level_model_source[1] = "two.glb";
    given.level_model_scale[1] = 2.0f;
    given.level_name[1] = "Second";
    given.level_menu_picture[1] = "two.png";
    given.page_group = "RaC3";
    given.vendor = ORW_VENDOR_GADGETRON;

    given.size = sizeof given;
    CHECK(weapon_desc::read(&given, &read));
    CHECK(read.pickup_ammo == 7 && read.level_model_source[1] == given.level_model_source[1]);
    CHECK(read.level_name[1] == given.level_name[1] && read.level_menu_picture[1] == given.level_menu_picture[1]);

    CHECK(read.page_group == given.page_group && read.vendor == ORW_VENDOR_GADGETRON);

    // 0.68.x.
    given.size = offsetof(orw_weapon_desc, vendor);
    CHECK(weapon_desc::read(&given, &read));
    CHECK(read.page_group == given.page_group && read.vendor == ORW_VENDOR_MEGACORP);

    // 0.61.0 to 0.67.0.
    given.size = offsetof(orw_weapon_desc, page_group);
    CHECK(weapon_desc::read(&given, &read));
    CHECK(read.page_group == nullptr && read.level_menu_picture[1] == given.level_menu_picture[1]);

    // 0.60.0.
    given.size = offsetof(orw_weapon_desc, level_menu_picture);
    CHECK(weapon_desc::read(&given, &read));
    CHECK(read.level_name[1] == given.level_name[1] && read.level_menu_picture[1] == nullptr);

    // 0.59.0.
    given.size = offsetof(orw_weapon_desc, level_name);
    CHECK(weapon_desc::read(&given, &read));
    CHECK(read.level_model_scale[1] == 2.0f && read.level_name[1] == nullptr);

    // 0.56.0 to 0.58.0.
    given.size = offsetof(orw_weapon_desc, level_model_source);
    CHECK(weapon_desc::read(&given, &read));
    CHECK(read.pickup_ammo == 7 && read.icon_picture == given.icon_picture && read.level_model_source[1] == nullptr);
    CHECK(read.size == sizeof read);

    // 0.41.0 to 0.55.x, then 0.39.0, then 0.37.0.
    given.size = offsetof(orw_weapon_desc, pickup_ammo);
    CHECK(weapon_desc::read(&given, &read));
    CHECK(read.pickup_ammo == 0 && read.icon_picture == given.icon_picture);
    given.size = offsetof(orw_weapon_desc, icon_picture);
    CHECK(weapon_desc::read(&given, &read));
    CHECK(read.icon_picture == nullptr && read.menu_picture == given.menu_picture);
    given.size = offsetof(orw_weapon_desc, menu_picture);
    CHECK(weapon_desc::read(&given, &read));
    CHECK(read.menu_picture == nullptr && read.name == given.name);

    // A field is never cut in two, and nothing shorter is taken.
    given.size = offsetof(orw_weapon_desc, icon_picture) + 4;
    CHECK(weapon_desc::read(&given, &read) && read.icon_picture == nullptr);
    given.size = offsetof(orw_weapon_desc, menu_picture) - 8;
    CHECK(!weapon_desc::read(&given, &read));
    CHECK(!weapon_desc::read(nullptr, &read));

    // One from a newer framework's header: what is known here is read.
    struct Newer {
        orw_weapon_desc known;
        std::uint64_t more[4];
    } newer{given, {1, 2, 3, 4}};
    newer.known.size = sizeof newer;
    CHECK(weapon_desc::read(&newer.known, &read) && read.pickup_ammo == 7 && read.size == sizeof read);
}

std::vector<char> glb_naming(const std::string& uri) {
    std::string json = "{\"images\":[{\"uri\":\"" + uri + "\"}]}";
    json.resize((json.size() + 3) / 4 * 4, ' ');
    const std::uint32_t head[5] = {0x46546C67, 2, static_cast<std::uint32_t>(20 + json.size()),
                                   static_cast<std::uint32_t>(json.size()), 0x4E4F534A};
    std::vector<char> glb(reinterpret_cast<const char*>(head), reinterpret_cast<const char*>(head) + sizeof head);
    glb.insert(glb.end(), json.begin(), json.end());
    return glb;
}

void test_models() {
    using namespace model_files;
    const fs::path base = fs::temp_directory_path() / "orw_service_input_test";
    fs::remove_all(base);
    const fs::path mod = base / "mod", to = base / "framework" / "models" / "mod";
    write_file(mod / "guns" / "a.glb", glb_naming("../pictures/a.png"));
    write_file(mod / "pictures" / "a.png", {'p'});
    int pictures = 0;
    CHECK(copy(mod / "guns" / "a.glb", "guns/a.glb", to, &pictures).empty() && pictures == 1);
    CHECK(read_file(to / "guns" / "a.glb") == read_file(mod / "guns" / "a.glb"));
    CHECK(read_file(to / "pictures" / "a.png") == std::vector<char>{'p'});

    // A picture outside the mod's folder is not copied. A missing one, or model, is an error.
    write_file(base / "secret.png", {'s'});
    write_file(mod / "b.glb", glb_naming("../secret.png"));
    pictures = 0;
    CHECK(copy(mod / "b.glb", "b.glb", to, &pictures).empty() && pictures == 0);
    CHECK(!fs::exists(base / "framework" / "models" / "secret.png"));
    write_file(mod / "c.glb", glb_naming("missing.png"));
    CHECK(!copy(mod / "c.glb", "c.glb", to, &pictures).empty());
    CHECK(!copy(mod / "d.glb", "d.glb", to, &pictures).empty());

    CHECK(inside("a.glb") && inside("guns/a.glb"));
    CHECK(!inside("") && !inside("../a.glb") && !inside("/a.glb") && !inside("a.obj") && !inside(".."));
    CHECK(one_folder("my-mod") && !one_folder("") && !one_folder("..") && !one_folder("a/b") && !one_folder("a\\b"));
    fs::remove_all(base);
}

}  // namespace

int main() {
    test_descriptions();
    test_models();
    if (g_failures == 0) std::printf("service_input_test: all passed\n");
    return g_failures == 0 ? 0 : 1;
}
