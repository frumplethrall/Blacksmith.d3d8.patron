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

constexpr std::array<RowFn, kConvCount> make_conv_table() noexcept {
    std::array<RowFn, kConvCount> t{};
    t[kConvRgb24] = &row_rgb24;
    t[kConvX1R5G5B5] = &row_x1r5g5b5;
    t[kConvA1R5G5B5] = &row_a1r5g5b5;
    t[kConvA4R4G4B4] = &row_a4r4g4b4;
    t[kConvX4R4G4B4] = &row_x4r4g4b4;
    t[kConvR3G3B2] = &row_r3g3b2;
    t[kConvA8R3G3B2] = &row_a8r3g3b2;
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
