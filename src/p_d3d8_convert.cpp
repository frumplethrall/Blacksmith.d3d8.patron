/*
 * d3d8.patron/src/p_d3d8_convert.cpp
 * Table-driven O(1) DirectX 8 legacy pixel and 8-bit palette row converters.
 */
#include "p_d3d8_convert.hpp"

#include <array>

namespace d3d8 {
namespace {

using RowFn = void (*)(uint8_t *dst, const uint8_t *src, uint32_t w, const uint32_t *pal) noexcept;

inline uint8_t expand5(uint32_t v) noexcept { return static_cast<uint8_t>((v << 3) | (v >> 2)); }
inline uint8_t expand4(uint32_t v) noexcept { return static_cast<uint8_t>((v << 4) | v); }
inline uint8_t expand3(uint32_t v) noexcept { return static_cast<uint8_t>((v << 5) | (v << 2) | (v >> 1)); }
inline uint8_t expand2(uint32_t v) noexcept { return static_cast<uint8_t>(v * 85u); }

inline void put_bgra(uint8_t *d, uint8_t b, uint8_t g, uint8_t r, uint8_t a) noexcept {
    d[0] = b;
    d[1] = g;
    d[2] = r;
    d[3] = a;
}

inline uint16_t rd16(const uint8_t *s) noexcept {
    return static_cast<uint16_t>(s[0] | (static_cast<uint16_t>(s[1]) << 8));
}

void row_rgb24(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept {
    for (uint32_t x = 0u; x < w; ++x) put_bgra(d + x * 4u, s[x * 3u], s[x * 3u + 1u], s[x * 3u + 2u], 255u);
}

void row_x8r8g8b8(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept {
    for (uint32_t x = 0u; x < w; ++x) put_bgra(d + x * 4u, s[x * 4u], s[x * 4u + 1u], s[x * 4u + 2u], 255u);
}

void row_1555(uint8_t *d, const uint8_t *s, uint32_t w, bool use_alpha) noexcept {
    for (uint32_t x = 0u; x < w; ++x) {
        uint16_t p = rd16(s + x * 2u);
        uint8_t a = (!use_alpha || (p & 0x8000u)) ? 255u : 0u;
        put_bgra(d + x * 4u, expand5(p & 31u), expand5((p >> 5) & 31u), expand5((p >> 10) & 31u), a);
    }
}
void row_x1r5g5b5(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept { row_1555(d, s, w, false); }
void row_a1r5g5b5(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept { row_1555(d, s, w, true); }

void row_4444(uint8_t *d, const uint8_t *s, uint32_t w, bool use_alpha) noexcept {
    for (uint32_t x = 0u; x < w; ++x) {
        uint16_t p = rd16(s + x * 2u);
        uint8_t a = use_alpha ? expand4((p >> 12) & 15u) : 255u;
        put_bgra(d + x * 4u, expand4(p & 15u), expand4((p >> 4) & 15u), expand4((p >> 8) & 15u), a);
    }
}
void row_a4r4g4b4(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept { row_4444(d, s, w, true); }
void row_x4r4g4b4(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept { row_4444(d, s, w, false); }

void row_r3g3b2(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept {
    for (uint32_t x = 0u; x < w; ++x) {
        uint8_t p = s[x];
        put_bgra(d + x * 4u, expand2(p & 3u), expand3((p >> 2) & 7u), expand3((p >> 5) & 7u), 255u);
    }
}

void row_a8r3g3b2(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept {
    for (uint32_t x = 0u; x < w; ++x) {
        uint8_t p = s[x * 2u];
        put_bgra(d + x * 4u, expand2(p & 3u), expand3((p >> 2) & 7u), expand3((p >> 5) & 7u), s[x * 2u + 1u]);
    }
}

void row_l8(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept {
    for (uint32_t x = 0u; x < w; ++x) put_bgra(d + x * 4u, s[x], s[x], s[x], 255u);
}

void row_a8l8(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept {
    for (uint32_t x = 0u; x < w; ++x) put_bgra(d + x * 4u, s[x * 2u], s[x * 2u], s[x * 2u], s[x * 2u + 1u]);
}

void row_a4l4(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept {
    for (uint32_t x = 0u; x < w; ++x) {
        uint8_t l = expand4(s[x] & 15u);
        put_bgra(d + x * 4u, l, l, l, expand4((s[x] >> 4) & 15u));
    }
}

void row_p8(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *pal) noexcept {
    for (uint32_t x = 0u; x < w; ++x) {
        uint32_t e = pal ? pal[s[x]] : 0xFFFFFFFFu;
        put_bgra(d + x * 4u, static_cast<uint8_t>(e >> 16), static_cast<uint8_t>(e >> 8),
                 static_cast<uint8_t>(e), static_cast<uint8_t>(e >> 24));
    }
}

void row_a8p8(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *pal) noexcept {
    for (uint32_t x = 0u; x < w; ++x) {
        uint32_t e = pal ? pal[s[x * 2u]] : 0xFFFFFFFFu;
        put_bgra(d + x * 4u, static_cast<uint8_t>(e >> 16), static_cast<uint8_t>(e >> 8),
                 static_cast<uint8_t>(e), s[x * 2u + 1u]);
    }
}

inline uint8_t clamp8(int32_t v) noexcept {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

void yuv_pair(uint8_t *d, int32_t y0, int32_t y1, int32_t u, int32_t v) noexcept {
    int32_t c0 = y0 - 16, c1 = y1 - 16, du = u - 128, dv = v - 128;
    int32_t r0 = (298 * c0 + 409 * dv + 128) >> 8;
    int32_t g0 = (298 * c0 - 100 * du - 208 * dv + 128) >> 8;
    int32_t b0 = (298 * c0 + 516 * du + 128) >> 8;
    put_bgra(d, clamp8(b0), clamp8(g0), clamp8(r0), 255u);
    int32_t r1 = (298 * c1 + 409 * dv + 128) >> 8;
    int32_t g1 = (298 * c1 - 100 * du - 208 * dv + 128) >> 8;
    int32_t b1 = (298 * c1 + 516 * du + 128) >> 8;
    put_bgra(d + 4u, clamp8(b1), clamp8(g1), clamp8(r1), 255u);
}

void row_uyvy(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept {
    for (uint32_t x = 0u; x + 1u < w; x += 2u) {
        const uint8_t *p = s + x * 2u;
        yuv_pair(d + x * 4u, p[1], p[3], p[0], p[2]);
    }
}

void row_yuy2(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept {
    for (uint32_t x = 0u; x + 1u < w; x += 2u) {
        const uint8_t *p = s + x * 2u;
        yuv_pair(d + x * 4u, p[0], p[2], p[1], p[3]);
    }
}

void row_bump_snorm(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept {
    for (uint32_t x = 0u; x < w; ++x) put_bgra(d + x * 4u, s[x * 4u], s[x * 4u + 1u], s[x * 4u + 2u] >> 1, 127u);
}

void row_l6v5u5(uint8_t *d, const uint8_t *s, uint32_t w, const uint32_t *) noexcept {
    for (uint32_t x = 0u; x < w; ++x) {
        uint16_t p = rd16(s + x * 2u);
        put_bgra(d + x * 4u, static_cast<uint8_t>((p & 31u) << 3),
                 static_cast<uint8_t>(((p >> 5) & 31u) << 3),
                 static_cast<uint8_t>(((p >> 10) & 63u) << 1), 127u);
    }
}

constexpr std::array<RowFn, kConvCount> make_conv_table() noexcept {
    std::array<RowFn, kConvCount> t{};
    t[kConvRgb24] = &row_rgb24;
    t[kConvX8R8G8B8] = &row_x8r8g8b8;
    t[kConvX1R5G5B5] = &row_x1r5g5b5;
    t[kConvA1R5G5B5] = &row_a1r5g5b5;
    t[kConvA4R4G4B4] = &row_a4r4g4b4;
    t[kConvX4R4G4B4] = &row_x4r4g4b4;
    t[kConvR3G3B2] = &row_r3g3b2;
    t[kConvA8R3G3B2] = &row_a8r3g3b2;
    t[kConvP8] = &row_p8;
    t[kConvA8P8] = &row_a8p8;
    t[kConvL8] = &row_l8;
    t[kConvA8L8] = &row_a8l8;
    t[kConvA4L4] = &row_a4l4;
    t[kConvL6V5U5] = &row_l6v5u5;
    t[kConvX8L8V8U8] = &row_bump_snorm;
    t[kConvW11V11U10] = &row_bump_snorm;
    t[kConvA2W10V10U10] = &row_bump_snorm;
    t[kConvUyvy] = &row_uyvy;
    t[kConvYuy2] = &row_yuy2;
    return t;
}

constexpr auto kConvTable = make_conv_table();

} // namespace

bool convert_surface_rows(const ConvertRect &r) noexcept {
    if (!r.fmt || !r.src || !r.dst || r.width == 0u || r.height == 0u) return false;
    uint32_t idx = static_cast<uint32_t>(r.fmt->conv);
    if (idx >= kConvTable.size() || !kConvTable[idx]) return false;
    RowFn fn = kConvTable[idx];
    for (uint32_t y = 0u; y < r.height; ++y) {
        fn(r.dst + static_cast<size_t>(y) * r.dst_pitch,
           r.src + static_cast<size_t>(y) * r.src_pitch, r.width, r.palette);
    }
    return true;
}

} // namespace d3d8
