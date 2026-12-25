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

void pack_sampler(const uint32_t tss[kTssMax], bs_core_sampler_desc_t &out) noexcept {
    bs_mem::zero_obj(out);
    uint32_t min_l = tss[17] >= 2u ? 1u : 0u;
    uint32_t mag_l = tss[16] >= 2u ? 1u : 0u;
    uint32_t mip = (tss[18] == 0u) ? 3u : ((tss[18] == 1u) ? 1u : 2u);
    uint32_t aniso = 1u;
    if (tss[17] == 3u || tss[16] == 3u) {
        aniso = tss[21] < 1u ? 1u : (tss[21] > 15u ? 15u : tss[21]);
    }
    out.min_mag_linear = min_l | (mip << 1u) | (aniso << 4u) | (1u << 12u) | (mag_l << 13u);
    if (tss[20] > 0u) {
        out.min_mag_linear |= BS_CORE_SMP_EXACT_LOD_BIT;
        out.lod_min = static_cast<float>(tss[20]);
        out.lod_max = 1000.0f;
    }
    uint32_t su = tss[13] < 6u ? kAddrMode[tss[13]] : 2u;
    uint32_t sv = tss[14] < 6u ? kAddrMode[tss[14]] : 2u;
    uint32_t sw = tss[25] < 6u ? kAddrMode[tss[25]] : 2u;
    uint32_t bcol = tss[15] == 0xFFFFFFFFu ? 2u : ((tss[15] & 0xFF000000u) != 0u ? 1u : 0u);
    out.addr_clamp = 0xE0000000u | su | (sv << 4u) | (sw << 8u) | (bcol << 12u);
    out.lod_bias = u32_f32(tss[19]);
}

void pack_ds_blend(const DeviceState &st, bool has_depth, ResolvedDrawState &out) noexcept {
    bs_mem::zero_obj(out.ds_desc);
    uint32_t zf = st.rs[23] < 9u ? kCmpFunc[st.rs[23]] : 3u;
    out.ds_desc.depth_compare_func = (has_depth && st.rs[7] != 0u) ? zf : 7u;
    out.ds_desc.depth_write_enable = (has_depth && st.rs[7] != 0u && st.rs[14] != 0u) ? 1u : 0u;
    out.ds_desc.stencil_enable = (has_depth && st.rs[52] != 0u) ? 1u : 0u;
    bs_core_stencil_face_t face{};
    face.fail_op = st.rs[53] < 9u ? kStencilOp[st.rs[53]] : 0u;
    face.depth_fail_op = st.rs[54] < 9u ? kStencilOp[st.rs[54]] : 0u;
    face.pass_op = st.rs[55] < 9u ? kStencilOp[st.rs[55]] : 0u;
    face.compare_func = st.rs[56] < 9u ? kCmpFunc[st.rs[56]] : 7u;
    face.read_mask = st.rs[58] & 0xFFu;
    face.write_mask = st.rs[59] & 0xFFu;
    out.ds_desc.front = face;
    out.ds_desc.back = face;
    out.stencil_ref = st.rs[57] & 0xFFu;
    uint32_t bop = st.rs[171] < 6u ? kBlendOp[st.rs[171]] : 0u;
    out.blend_enable = (st.rs[27] != 0u ? 1u : 0u) | (bop << 1u);
    uint32_t sb = st.rs[19] < 14u ? kBlendFactor[st.rs[19]] : 1u;
    uint32_t db = st.rs[20] < 14u ? kBlendFactor[st.rs[20]] : 0u;
    if (st.rs[19] == 12u) {
        sb = 4u;
        db = 5u;
    } else if (st.rs[19] == 13u) {
        sb = 5u;
        db = 4u;
    }
    out.blend_factors = sb | (db << 5u) | (sb << 10u) | (db << 15u);
    out.write_mask = (st.rs[168] & 0x0Fu) | 0x10u;
}

void pack_vp_raster(const DeviceState &st, uint32_t rt_w, uint32_t rt_h,
                    ResolvedDrawState &out) noexcept {
    uint32_t vx = (st.vp_set && st.vp.width > 0u) ? st.vp.x : 0u;
    uint32_t vy = (st.vp_set && st.vp.height > 0u) ? st.vp.y : 0u;
    uint32_t vw = (st.vp_set && st.vp.width > 0u) ? st.vp.width : rt_w;
    uint32_t vh = (st.vp_set && st.vp.height > 0u) ? st.vp.height : rt_h;
    float zn = st.vp_set ? st.vp.min_z : 0.0f;
    float zf = st.vp_set ? st.vp.max_z : 1.0f;
    if (vw == 0u) vw = 1u;
    if (vh == 0u) vh = 1u;
    out.vp_sc.vp_x = static_cast<float>(vx);
    out.vp_sc.vp_y = static_cast<float>(vy);
    out.vp_sc.vp_w = static_cast<float>(vw);
    out.vp_sc.vp_h = static_cast<float>(vh);
    out.vp_sc.vp_znear = zn;
    out.vp_sc.vp_zfar = zf;
    uint32_t sx = vx < rt_w ? vx : (rt_w > 0u ? rt_w - 1u : 0u);
    uint32_t sy = vy < rt_h ? vy : (rt_h > 0u ? rt_h - 1u : 0u);
    uint32_t sw = (sx + vw <= rt_w) ? vw : (rt_w > sx ? rt_w - sx : 1u);
    uint32_t sh = (sy + vh <= rt_h) ? vh : (rt_h > sy ? rt_h - sy : 1u);
    out.vp_sc.sc_x = sx;
    out.vp_sc.sc_y = sy;
    out.vp_sc.sc_w = sw;
    out.vp_sc.sc_h = sh;
    out.vp_sc.cull_mode = st.rs[22] < 4u ? kCullMode[st.rs[22]] : 2u;
    out.vp_sc.winding = BS_CORE_WINDING_CW;
    bs_mem::zero_obj(out.raster);
    out.raster.mask = BS_CORE_RASTER_FILL_MODE_BIT | BS_CORE_RASTER_DEPTH_BIAS_BIT;
    out.raster.fill_mode_lines = (st.rs[8] == 2u) ? 1u : 0u;
    out.raster.depth_bias = -static_cast<float>(st.rs[47]) * 0.0001f;
}

} // namespace
} // namespace d3d8
