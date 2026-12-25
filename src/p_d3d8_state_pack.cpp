/*
 * d3d8.patron/src/p_d3d8_state_pack.cpp
 * Table-driven DX8 -> Metal 4 state packer: constexpr blend/compare/stencil/
 * sampler mapping tables, freestanding matrix/light math, and ResolvedDrawState.
 */
#include "p_d3d8_state_priv.hpp"
#include "p_d3d8_device.hpp"

namespace d3d8 {
namespace {

constexpr uint8_t kBlendFactor[14] = {
    1u, 0u, 1u, 2u, 3u, 4u, 5u, 8u, 9u, 6u, 7u, 10u, 4u, 5u,
};
constexpr uint8_t kBlendOp[6]   = {0u, 0u, 1u, 2u, 3u, 4u};
constexpr uint8_t kCmpFunc[9]   = {7u, 0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u};
constexpr uint8_t kStencilOp[9] = {0u, 0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u};
constexpr uint8_t kAddrMode[6]  = {2u, 2u, 3u, 0u, 5u, 1u};
constexpr uint8_t kCullMode[4]  = {0u, 0u, 1u, 2u};

float u32_f32(uint32_t u) noexcept { return __builtin_bit_cast(float, u); }

void unpack_rgba(uint32_t c, float out[4]) noexcept {
    constexpr float s = 1.0f / 255.0f;
    out[0] = static_cast<float>((c >> 16u) & 0xFFu) * s;
    out[1] = static_cast<float>((c >> 8u) & 0xFFu) * s;
    out[2] = static_cast<float>(c & 0xFFu) * s;
    out[3] = static_cast<float>((c >> 24u) & 0xFFu) * s;
}

float fast_cos(float x) noexcept {
    constexpr float kPi = 3.14159265f;
    constexpr float kTwoPi = 6.28318530f;
    constexpr float kHalfPi = 1.57079632f;
    if (x < 0.0f) x = -x;
    int turns = static_cast<int>(x / kTwoPi);
    x -= static_cast<float>(turns) * kTwoPi;
    if (x > kPi) x = kTwoPi - x;
    float sign = 1.0f;
    if (x > kHalfPi) {
        x = kPi - x;
        sign = -1.0f;
    }
    float x2 = x * x;
    return sign * (1.0f - x2 * (0.5f - x2 * (0.04166667f - x2 * 0.00138889f)));
}

void vec4_mul_mat4(const float v[4], const float m[16], float out[4]) noexcept {
    for (uint32_t c = 0u; c < 4u; ++c) {
        out[c] = v[0] * m[c] + v[1] * m[4u + c] + v[2] * m[8u + c] + v[3] * m[12u + c];
    }
}

void mat3_inv_transpose(const float m[16], float out[16]) noexcept {
    init_identity_mat4(out);
    float a00 = m[0], a01 = m[1], a02 = m[2];
    float a10 = m[4], a11 = m[5], a12 = m[6];
    float a20 = m[8], a21 = m[9], a22 = m[10];
    float c00 = a11 * a22 - a12 * a21;
    float c01 = a12 * a20 - a10 * a22;
    float c02 = a10 * a21 - a11 * a20;
    float det = a00 * c00 + a01 * c01 + a02 * c02;
    if (det > -1e-12f && det < 1e-12f) return;
    float inv = 1.0f / det;
    out[0]  = c00 * inv;
    out[1]  = c01 * inv;
    out[2]  = c02 * inv;
    out[4]  = (a02 * a21 - a01 * a22) * inv;
    out[5]  = (a00 * a22 - a02 * a20) * inv;
    out[6]  = (a01 * a20 - a00 * a21) * inv;
    out[8]  = (a01 * a12 - a02 * a11) * inv;
    out[9]  = (a02 * a10 - a00 * a12) * inv;
    out[10] = (a00 * a11 - a01 * a10) * inv;
}

} // namespace
} // namespace d3d8
