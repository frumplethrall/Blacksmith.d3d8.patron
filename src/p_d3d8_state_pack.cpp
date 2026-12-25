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
constexpr uint8_t kWriteMask[16] = {
    0x0u, 0x8u, 0x4u, 0xCu, 0x2u, 0xAu, 0x6u, 0xEu,
    0x1u, 0x9u, 0x5u, 0xDu, 0x3u, 0xBu, 0x7u, 0xFu,
};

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
    out.write_mask = static_cast<uint32_t>(kWriteMask[st.rs[168] & 0x0Fu]) | 0x10u;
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

uint32_t pack_ffp_lights(const DeviceState &st, FfpVsUniforms &u) noexcept {
    uint32_t mask = 0u;
    uint32_t slot = 0u;
    for (size_t i = 0u; i < st.lights.size() && slot < kMaxLights; ++i) {
        if (!st.lights[i] || !st.lights[i]->enabled || !st.lights[i]->defined) continue;
        const p_d3d8_wire_light_t &src = st.lights[i]->desc;
        FfpLight &dst = u.lights[slot];
        for (uint32_t k = 0u; k < 4u; ++k) {
            dst.diffuse[k] = src.diffuse[k];
            dst.specular[k] = src.specular[k];
            dst.ambient[k] = src.ambient[k];
        }
        float p_in[4] = {src.pos[0], src.pos[1], src.pos[2], 1.0f};
        float d_in[4] = {src.dir[0], src.dir[1], src.dir[2], 0.0f};
        vec4_mul_mat4(p_in, st.view, dst.pos_type);
        vec4_mul_mat4(d_in, st.view, dst.dir_range);
        dst.pos_type[3] = static_cast<float>(src.type);
        dst.dir_range[3] = src.range;
        dst.atten_falloff[0] = src.atten0;
        dst.atten_falloff[1] = src.atten1;
        dst.atten_falloff[2] = src.atten2;
        dst.atten_falloff[3] = src.falloff;
        dst.spot_angles[0] = fast_cos(src.theta * 0.5f);
        dst.spot_angles[1] = fast_cos(src.phi * 0.5f);
        mask |= (1u << slot);
        ++slot;
    }
    return mask;
}

bool op_uses_tex(uint32_t op, uint32_t a1, uint32_t a2, uint32_t a0, bool is_color) noexcept {
    if (op <= 1u) return false;
    if (op == 13u || op == 15u || (is_color && (op == 22u || op == 23u))) return true;
    if (op != 3u && (a1 & 0xFu) == 2u) return true;
    if (op != 2u && (a2 & 0xFu) == 2u) return true;
    return (op == 25u || op == 26u) && (a0 & 0xFu) == 2u;
}

bool tss_uses_tex(const uint32_t t[kTssMax]) noexcept {
    return op_uses_tex(t[1], t[2], t[3], t[26], true) ||
           op_uses_tex(t[4], t[5], t[6], t[27], false);
}

uint8_t pack_ffp_stages(const DeviceState &st, const uint8_t tex_kinds[kMaxStages],
                        FfpKey &key, FfpFsUniforms &fs_u) noexcept {
    uint8_t count = 0u;
    for (uint32_t s = 0u; s < kMaxStages; ++s) {
        const uint32_t *t = st.tss[s];
        FfpStageKey &sk = key.stages[s];
        uint32_t co = t[1];
        if (co <= 1u || (st.tex_h[s] == 0u && tss_uses_tex(t))) {
            sk.color_op = 1u;
            break;
        }
        sk.color_op = static_cast<uint8_t>(co);
        sk.color_arg1 = static_cast<uint8_t>(t[2]);
        sk.color_arg2 = static_cast<uint8_t>(t[3]);
        sk.color_arg0 = static_cast<uint8_t>(t[26]);
        sk.alpha_op = static_cast<uint8_t>(t[4]);
        sk.alpha_arg1 = static_cast<uint8_t>(t[5]);
        sk.alpha_arg2 = static_cast<uint8_t>(t[6]);
        sk.alpha_arg0 = static_cast<uint8_t>(t[27]);
        sk.tex_kind = tex_kinds[s];
        sk.tex_coord_idx = static_cast<uint8_t>(t[11] & 7u);
        sk.texgen_mode = static_cast<uint8_t>((t[11] >> 16u) & 3u);
        uint8_t xf = static_cast<uint8_t>(t[24] & 7u);
        if ((t[24] & 256u) != 0u) xf |= 0x80u;
        sk.tex_xform_flags = xf;
        sk.result_to_temp = ((t[28] & 0xFu) == 5u) ? 1u : 0u;
        fs_u.bump_mat[s][0] = u32_f32(t[7]);
        fs_u.bump_mat[s][1] = u32_f32(t[8]);
        fs_u.bump_mat[s][2] = u32_f32(t[9]);
        fs_u.bump_mat[s][3] = u32_f32(t[10]);
        fs_u.bump_lum[s][0] = u32_f32(t[22]);
        fs_u.bump_lum[s][1] = u32_f32(t[23]);
        ++count;
    }
    return count;
}

void pack_ffp_uniforms(const DeviceState &st, ResolvedDrawState &out) noexcept {
    FfpVsUniforms &v = out.vs_u;
    mat4_mul(st.world[0], st.view, v.wv);
    mat4_mul(v.wv, st.proj, v.wvp);
    for (uint32_t i = 0u; i < 16u; ++i) v.proj[i] = st.proj[i];
    mat3_inv_transpose(v.wv, v.norm_mat);
    v.viewport[0] = out.vp_sc.vp_x;
    v.viewport[1] = out.vp_sc.vp_y;
    v.viewport[2] = 2.0f / out.vp_sc.vp_w;
    v.viewport[3] = 2.0f / out.vp_sc.vp_h;
    for (uint32_t k = 0u; k < 4u; ++k) {
        v.mat_diffuse[k] = st.mat.diffuse[k];
        v.mat_ambient[k] = st.mat.ambient[k];
        v.mat_specular[k] = st.mat.specular[k];
        v.mat_emissive[k] = st.mat.emissive[k];
    }
    v.mat_specular[3] = st.mat.power;
    unpack_rgba(st.rs[139], v.global_ambient);
    float fs = u32_f32(st.rs[36]);
    float fe = u32_f32(st.rs[37]);
    float fd = u32_f32(st.rs[38]);
    float fspan = fe - fs;
    float inv_span = (fspan > 1e-6f || fspan < -1e-6f) ? (1.0f / fspan) : 1.0f;
    float fp[4] = {fs, fe, fd, inv_span};
    float pp[4] = {u32_f32(st.rs[154]), u32_f32(st.rs[155]), u32_f32(st.rs[166]), 0.0f};
    float ps[4] = {u32_f32(st.rs[158]), u32_f32(st.rs[159]), u32_f32(st.rs[160]), out.vp_sc.vp_h};
    for (uint32_t k = 0u; k < 4u; ++k) {
        v.fog_params[k] = fp[k];
        v.point_params[k] = pp[k];
        v.point_scale[k] = ps[k];
    }
    for (uint32_t p = 0u; p < kClipMax; ++p)
        for (uint32_t k = 0u; k < 4u; ++k) v.clip_planes[p][k] = st.clip_planes[p][k];
    for (uint32_t s = 0u; s < kMaxStages; ++s) {
        for (uint32_t i = 0u; i < 16u; ++i) v.tex_mat[s][i] = st.tex_m[s][i];
        v.stream_strides[s] = st.vb_stride[s];
    }
    for (uint32_t k = 0u; k < 4u; ++k) v.color_src[k] = st.rs[145u + k];
    unpack_rgba(st.rs[60], out.fs_u.tfactor);
    unpack_rgba(st.rs[34], out.fs_u.fog_color);
    out.fs_u.fog_alpha[0] = fs;
    out.fs_u.fog_alpha[1] = fe;
    out.fs_u.fog_alpha[2] = fd;
    out.fs_u.fog_alpha[3] = static_cast<float>(st.rs[24] & 0xFFu) / 255.0f;
}

} // namespace

int StateMgr::build_draw_state(const DrawStateInput &in, ResolvedDrawState &out) noexcept {
    LockGuard g(&lock_);
    if (!devs_ || !devs_->has_device(in.dev_h)) return P_D3D8_ERR_INVALID;
    DeviceState *st = impl_->find_or_create(in.dev_h);
    if (!st) return P_D3D8_ERR_NOMEM;
    bs_mem::zero_obj(out);
    pack_vp_raster(*st, in.rt_w, in.rt_h, out);
    pack_ds_blend(*st, in.has_depth != 0u, out);
    pack_ffp_uniforms(*st, out);
    out.ffp_key.fvf = in.fvf_or_vs;
    out.ffp_key.light_mask = pack_ffp_lights(*st, out.vs_u);
    out.ffp_key.clip_mask = st->rs[152] & 0x3Fu;
    out.ffp_key.lighting = st->rs[137] != 0u ? 1u : 0u;
    out.ffp_key.normalize_n = st->rs[143] != 0u ? 1u : 0u;
    out.ffp_key.local_viewer = st->rs[142] != 0u ? 1u : 0u;
    out.ffp_key.specular_en = st->rs[29] != 0u ? 1u : 0u;
    out.ffp_key.color_vertex = st->rs[141] != 0u ? 1u : 0u;
    out.ffp_key.fog_en = st->rs[28] != 0u ? 1u : 0u;
    out.ffp_key.vtx_fog_mode = static_cast<uint8_t>(st->rs[140] & 3u);
    out.ffp_key.tbl_fog_mode = static_cast<uint8_t>(st->rs[35] & 3u);
    out.ffp_key.range_fog = st->rs[48] != 0u ? 1u : 0u;
    out.ffp_key.alpha_test_en = st->rs[15] != 0u ? 1u : 0u;
    out.ffp_key.alpha_func = static_cast<uint8_t>(st->rs[25] & 0xFu);
    const bool is_pt = (in.prim_type == 1u);
    out.ffp_key.point_sprite = (is_pt && st->rs[156] != 0u) ? 1u : 0u;
    out.ffp_key.point_scale = (is_pt && st->rs[157] != 0u) ? 1u : 0u;
    out.ffp_key.flat_shade = (st->rs[9] == 1u) ? 1u : 0u;
    out.ffp_key.ffp_flags = is_pt ? kFfpFlagPointList : 0u;
    out.ffp_key.stage_count = pack_ffp_stages(*st, in.tex_kinds, out.ffp_key, out.fs_u);
    for (uint32_t s = 0u; s < kMaxStages; ++s) {
        pack_sampler(st->tss[s], out.samplers[s]);
        out.tex_h[s] = st->tex_h[s];
        out.vb_h[s] = st->vb_h[s];
        out.vb_stride[s] = st->vb_stride[s];
    }
    out.ib_h = st->ib_h;
    out.base_vtx = st->base_vtx;
    out.patch_segs_bits = st->rs[164];
    if (st->rs[151] != 0u || st->rs[167] != 0u)
        out.palette_count = st->max_world_used > 0u ? st->max_world_used : 1u;
    return P_D3D8_OK;
}

uint32_t StateMgr::copy_world_palette(uint32_t dev_h, float *dst_mat4, uint32_t max_mats) noexcept {
    LockGuard g(&lock_);
    const DeviceState *st = impl_->find_dev(dev_h);
    if (!st || !dst_mat4 || max_mats == 0u) return 0u;
    uint32_t n = st->max_world_used > 0u ? st->max_world_used : 1u;
    if (n > max_mats) n = max_mats;
    if (n > kWorldMax) n = kWorldMax;
    for (uint32_t i = 0u; i < n; ++i) mat4_mul(st->world[i], st->view, dst_mat4 + i * 16u);
    return n;
}

} // namespace d3d8
