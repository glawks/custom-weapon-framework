// 0.39.0 (docs/22): a custom weapon's own picture on the Weapons screen.
//
// The game streams each weapon's picture from disc into one of two buffers of the screen's
// MenuStream (D_00259E70, UpdateMenuResourceStream func_002DA328): an 8-bit picture of 256 by 256
// {+8 width, +0xC height, +0x20 a 256-colour palette (RGBA, alpha 0..0x80, PS2 CSM1 order),
// +0x420 pixels}. State 2 shows buffer 0 (index +0x50), state 4 buffer 1 (+0x54). While a custom
// weapon with a picture is under the cursor on page 2 and the shown buffer holds its look's
// picture, the framework paints its own into that buffer; when it leaves, that buffer's index is
// set to -1 so the game reads the stock picture again. The full-size picture goes to the port
// with sharp_cells (SDK 1.36), keyed by the painted colours, so it is drawn sharp.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace weapon_picture {

constexpr int kSize = 256;        // the game's picture, texels
constexpr int kScale = 4;         // the sharper picture: 1024 by 1024
constexpr float kAspect = 1.5f;   // the picture's shape on screen (width / height)
// 0.39.1: 255 colours of the picture; index 255 is see-through, for the texels the game's own
// picture hides (the frame's cut corners), painted where the stock picture is see-through.
constexpr std::size_t kColours = 255;
constexpr std::uint8_t kClear = 255;

struct Picture {
    std::array<std::uint32_t, 256> palette{};  // RGBA, alpha 0..0x80, by colour index
    std::vector<std::uint8_t> pixels;          // kSize * kSize indices
    std::vector<std::uint8_t> rgb;             // the painted colours, kSize * kSize * 3
    std::vector<std::uint8_t> sharp;           // (kSize * kScale)^2 * 3
};

// PS2 CSM1 palettes swap index bits 3 and 4.
inline int csm1(int i) { return (i & 0xE7) | ((i & 0x08) << 1) | ((i & 0x10) >> 1); }

// `rgba` is w by h, 4 bytes a pixel. The picture is fitted (centred, kept in shape) into the
// screen's kAspect box; the rest is see-through. Empty `why` on success.
inline bool make(const std::uint8_t* rgba, int w, int h, Picture* out, std::string* why) {
    if (rgba == nullptr || w <= 0 || h <= 0) {
        *why = "no pixels";
        return false;
    }
    const int big = kSize * kScale;
    // The box in the square texture's 0..1 space: the texture is shown stretched to kAspect.
    const float img = static_cast<float>(w) / static_cast<float>(h);
    float bw = 1.0f, bh = 1.0f;
    if (img > kAspect) bh = kAspect / img; else bw = img / kAspect;
    const float bx = (1.0f - bw) * 0.5f, by = (1.0f - bh) * 0.5f;
    std::vector<float> hi(static_cast<std::size_t>(big) * big * 4, 0.0f);
    auto at = [&](int x, int y, int c) -> float {
        x = std::clamp(x, 0, w - 1);
        y = std::clamp(y, 0, h - 1);
        return rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4 + static_cast<std::size_t>(c)];
    };
    for (int y = 0; y < big; ++y)
        for (int x = 0; x < big; ++x) {
            const float u = (static_cast<float>(x) + 0.5f) / big, v = (static_cast<float>(y) + 0.5f) / big;
            if (u < bx || u >= bx + bw || v < by || v >= by + bh) continue;
            // Area of the source this texel covers, averaged on a 3 by 3 grid of bilinear samples.
            const float sx0 = (u - bx) / bw * w, sy0 = (v - by) / bh * h;
            const float fx = static_cast<float>(w) / (bw * big), fy = static_cast<float>(h) / (bh * big);
            float acc[4] = {0, 0, 0, 0};
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i) {
                    const float sx = sx0 + i * fx / 3.0f - 0.5f, sy = sy0 + j * fy / 3.0f - 0.5f;
                    const int ix = static_cast<int>(std::floor(sx)), iy = static_cast<int>(std::floor(sy));
                    const float ax = sx - ix, ay = sy - iy;
                    for (int c = 0; c < 4; ++c)
                        acc[c] += (at(ix, iy, c) * (1 - ax) + at(ix + 1, iy, c) * ax) * (1 - ay) +
                                  (at(ix, iy + 1, c) * (1 - ax) + at(ix + 1, iy + 1, c) * ax) * ay;
                }
            float* p = &hi[(static_cast<std::size_t>(y) * big + static_cast<std::size_t>(x)) * 4];
            for (int c = 0; c < 4; ++c) p[c] = acc[c] / 9.0f;
        }
    // The game's size: each texel the average of kScale by kScale (colour weighted by opacity).
    std::vector<std::array<float, 4>> lo(static_cast<std::size_t>(kSize) * kSize);
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x) {
            float a = 0, r = 0, g = 0, b = 0;
            for (int j = 0; j < kScale; ++j)
                for (int i = 0; i < kScale; ++i) {
                    const float* p = &hi[(static_cast<std::size_t>(y * kScale + j) * big + static_cast<std::size_t>(x * kScale + i)) * 4];
                    a += p[3];
                    r += p[0] * p[3];
                    g += p[1] * p[3];
                    b += p[2] * p[3];
                }
            const float n = static_cast<float>(kScale * kScale);
            lo[static_cast<std::size_t>(y) * kSize + static_cast<std::size_t>(x)] =
                a > 0 ? std::array<float, 4>{r / a, g / a, b / a, a / n} : std::array<float, 4>{0, 0, 0, 0};
        }
    // 256 colours: median cut on (r, g, b, a).
    const std::size_t count = lo.size();
    std::vector<std::uint32_t> idx(count);
    for (std::size_t i = 0; i < count; ++i) idx[i] = static_cast<std::uint32_t>(i);
    struct Box { std::size_t from, to; };
    std::vector<Box> boxes{{0, count}};
    auto range = [&](const Box& bx2, int* channel) {
        float best = -1;
        for (int c = 0; c < 4; ++c) {
            float mn = 1e9f, mx = -1e9f;
            for (std::size_t i = bx2.from; i < bx2.to; ++i) {
                const float val = lo[idx[i]][static_cast<std::size_t>(c)] * (c == 3 ? 1.5f : 1.0f);
                mn = std::min(mn, val);
                mx = std::max(mx, val);
            }
            if (mx - mn > best) {
                best = mx - mn;
                *channel = c;
            }
        }
        return best;
    };
    while (boxes.size() < kColours) {
        int pick = -1, channel = 0;
        float widest = 0;
        for (std::size_t k = 0; k < boxes.size(); ++k) {
            if (boxes[k].to - boxes[k].from < 2) continue;
            int c = 0;
            const float r = range(boxes[k], &c);
            if (r > widest) {
                widest = r;
                pick = static_cast<int>(k);
                channel = c;
            }
        }
        if (pick < 0) break;
        Box& bx2 = boxes[static_cast<std::size_t>(pick)];
        const std::size_t mid = (bx2.from + bx2.to) / 2;
        std::nth_element(idx.begin() + static_cast<std::ptrdiff_t>(bx2.from), idx.begin() + static_cast<std::ptrdiff_t>(mid),
                         idx.begin() + static_cast<std::ptrdiff_t>(bx2.to), [&](std::uint32_t l, std::uint32_t r) {
                             return lo[l][static_cast<std::size_t>(channel)] < lo[r][static_cast<std::size_t>(channel)];
                         });
        const Box second{mid, bx2.to};
        bx2.to = mid;
        boxes.push_back(second);
    }
    std::vector<std::array<float, 4>> pal(boxes.size());
    for (std::size_t k = 0; k < boxes.size(); ++k) {
        std::array<float, 4> s{0, 0, 0, 0};
        for (std::size_t i = boxes[k].from; i < boxes[k].to; ++i)
            for (int c = 0; c < 4; ++c) s[static_cast<std::size_t>(c)] += lo[idx[i]][static_cast<std::size_t>(c)];
        const float n = static_cast<float>(std::max<std::size_t>(1, boxes[k].to - boxes[k].from));
        for (int c = 0; c < 4; ++c) s[static_cast<std::size_t>(c)] /= n;
        pal[k] = s;
    }
    out->palette.fill(0);
    for (std::size_t k = 0; k < pal.size(); ++k) {
        const auto q = [](float v) { return static_cast<std::uint32_t>(std::clamp(std::lround(v), 0L, 255L)); };
        const std::uint32_t a = static_cast<std::uint32_t>(std::clamp(std::lround(pal[k][3] * 128.0f / 255.0f), 0L, 128L));
        out->palette[k] = q(pal[k][0]) | q(pal[k][1]) << 8 | q(pal[k][2]) << 16 | a << 24;
    }
    out->pixels.assign(count, 0);
    out->rgb.assign(count * 3, 0);
    for (std::size_t i = 0; i < count; ++i) {
        float best = 1e30f;
        std::size_t bi = 0;
        for (std::size_t k = 0; k < pal.size(); ++k) {
            float d = 0;
            for (int c = 0; c < 4; ++c) {
                const float e = (lo[i][static_cast<std::size_t>(c)] - pal[k][static_cast<std::size_t>(c)]) * (c == 3 ? 1.5f : 1.0f);
                d += e * e;
            }
            if (d < best) {
                best = d;
                bi = k;
            }
        }
        out->pixels[i] = static_cast<std::uint8_t>(bi);
        const std::uint32_t c = out->palette[bi];
        out->rgb[i * 3] = static_cast<std::uint8_t>(c & 0xFF);
        out->rgb[i * 3 + 1] = static_cast<std::uint8_t>((c >> 8) & 0xFF);
        out->rgb[i * 3 + 2] = static_cast<std::uint8_t>((c >> 16) & 0xFF);
    }
    out->sharp.assign(static_cast<std::size_t>(big) * big * 3, 0);
    for (std::size_t i = 0; i < static_cast<std::size_t>(big) * big; ++i)
        for (int c = 0; c < 3; ++c)
            out->sharp[i * 3 + static_cast<std::size_t>(c)] =
                static_cast<std::uint8_t>(std::clamp(std::lround(hi[i * 4 + static_cast<std::size_t>(c)]), 0L, 255L));
    why->clear();
    return true;
}

}  // namespace weapon_picture
