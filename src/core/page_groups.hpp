// 0.68.0: which page each custom weapon goes on, for the weapon grids and the vendor alike.
//
// A weapon may name a page group. Weapons of one group share pages, whichever mods they come from:
// a group starts a page of its own and goes on to the next when it is full. Weapons without a group
// fill the room left on those pages, first page first, and only then take pages of their own.
#pragma once

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace orw {

inline constexpr std::size_t kMaxPageGroup = 24;  // characters, so it fits the page line

// Short enough and printable ASCII ("" is none).
inline bool valid_page_group(std::string_view name) {
    return name.size() <= kMaxPageGroup && std::all_of(name.begin(), name.end(), [](char c) { return c >= 32 && c <= 126; });
}

// What two spellings of a group have in common: capitals, spaces, '-' and '_' don't count.
inline std::string page_group_key(std::string_view name) {
    std::string key;
    for (const char c : name) {
        if (c == ' ' || c == '-' || c == '_') continue;
        key += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return key;
}

struct GroupPage {
    std::string group;               // "" for no group
    std::vector<std::size_t> items;  // indexes into the names given
};

// The pages for items whose groups are `names` ("" for none), `per_page` a page. Items keep their
// order within a group. `all` is the group of every registered weapon, in order: groups come in the
// order of their first weapon there, spelled as it spells them, so that they are the same on every
// screen and don't change places when a weapon is bought. No items: no pages.
inline std::vector<GroupPage> pages_by_group(const std::vector<std::string_view>& names,
                                             const std::vector<std::string_view>& all, std::size_t per_page) {
    struct Group {
        std::string key;
        std::string name;
        std::vector<std::size_t> items;
    };
    std::vector<Group> groups;
    const auto find = [&](const std::string& key) {
        return std::find_if(groups.begin(), groups.end(), [&](const Group& g) { return g.key == key; });
    };
    for (const std::string_view name : all) {
        std::string key = page_group_key(name);
        if (!key.empty() && find(key) == groups.end()) groups.push_back({std::move(key), std::string(name), {}});
    }
    std::vector<std::size_t> loose;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto group = find(page_group_key(names[i]));
        (group == groups.end() ? loose : group->items).push_back(i);
    }
    std::vector<GroupPage> pages;
    for (const Group& g : groups)
        for (std::size_t i = 0; i < g.items.size(); ++i) {
            if (i % per_page == 0) pages.push_back({g.name, {}});
            pages.back().items.push_back(g.items[i]);
        }
    std::size_t page = 0;
    for (const std::size_t i : loose) {
        while (page < pages.size() && pages[page].items.size() >= per_page) ++page;
        if (page == pages.size()) pages.emplace_back();
        pages[page].items.push_back(i);
    }
    return pages;
}

}  // namespace orw
