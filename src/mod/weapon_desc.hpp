// 0.59.0: reads the description a weapon mod registers, whichever service.h it was built against.
#pragma once

#include "openrac-weapons/service.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

namespace weapon_desc {

// The shortest there has been: 0.37.0's, which ended before menu_picture.
constexpr std::size_t kShortest = offsetof(orw_weapon_desc, menu_picture);
static_assert(sizeof(orw_weapon_desc) % 8 == 0 && kShortest % 8 == 0, "a copied field would be cut in two");

// Copies `given` into *out: what an older one lacks is 0, and what a newer one adds is left out.
// False for none, or one shorter than any there has been.
inline bool read(const orw_weapon_desc* given, orw_weapon_desc* out) {
    if (given == nullptr || given->size < kShortest) return false;
    // Whole fields only: every description there has been is a multiple of 8 bytes long.
    const std::size_t bytes = std::min<std::size_t>(given->size, sizeof *out) & ~std::size_t{7};
    std::memset(static_cast<void*>(out), 0, sizeof *out);
    std::memcpy(static_cast<void*>(out), given, bytes);
    out->size = sizeof *out;
    return true;
}

}  // namespace weapon_desc
