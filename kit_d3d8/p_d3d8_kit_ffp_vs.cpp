/*
 * d3d8.patron/kit_d3d8/p_d3d8_kit_ffp_vs.cpp
 * Specialized Direct3D 8 fixed-function vertex shader AIR generator:
 * XYZ/XYZRHW, indexed skinning, 8 lights, vertex fog, point-size, clip planes,
 * and texgen + texture matrix transform.
 */
#include "p_d3d8_kit_mir.hpp"
#include <array>

namespace d3d8::kit {
namespace {

struct FfpVsCtx {
    Module              &m;
    Builder             &b;
    const FfpKey        &key;
    const VtxDeclLayout &decl;
    ValueId              ab, vs_u;
    ValueId              raw_pos, raw_nrm, wts, idxs;
    ValueId              view_p, clip_p, view_n;
    ValueId              vtx_diff, vtx_spec;
    ValueId              out_diff, out_spec;
};

ValueId load_vs_f4(FfpVsCtx &c, uint32_t off) noexcept {
    return emit_buf_load(c.m, c.b, c.vs_u, 2u, c.m.c_i32(static_cast<int32_t>(off)), c.m.ty_f4(), 16u);
}

ValueId emit_rhw_pos(FfpVsCtx &c) noexcept {
    ValueId vp = load_vs_f4(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, viewport)));
    ValueId rhw = c.b.extract_elt(c.raw_pos, 3u);
    ValueId one = c.m.c_float(1.0f);
    ValueId safe = c.b.select(c.b.fcmp(FCmpPred::OEq, rhw, c.m.c_float(0.0f)), one, rhw);
    ValueId iw = c.b.binop(Op::FDiv, one, safe);
    ValueId dx = c.b.binop(Op::FSub, c.b.extract_elt(c.raw_pos, 0u), c.b.extract_elt(vp, 0u));
    ValueId dy = c.b.binop(Op::FSub, c.b.extract_elt(c.raw_pos, 1u), c.b.extract_elt(vp, 1u));
    ValueId nx = c.b.binop(Op::FSub, c.b.binop(Op::FMul, dx, c.b.extract_elt(vp, 2u)), one);
    ValueId ny = c.b.binop(Op::FSub, one, c.b.binop(Op::FMul, dy, c.b.extract_elt(vp, 3u)));
    return c.b.make_f4(c.b.binop(Op::FMul, nx, iw), c.b.binop(Op::FMul, ny, iw),
                       c.b.binop(Op::FMul, c.b.extract_elt(c.raw_pos, 2u), iw), iw);
}

ValueId mat4_mul_dyn(Module &m, Builder &b, ValueId ptr, ValueId off, ValueId v) noexcept {
    ValueId r0 = emit_buf_load(m, b, ptr, 2u, off, m.ty_f4(), 16u);
    ValueId r1 = emit_buf_load(m, b, ptr, 2u, b.binop(Op::Add, off, m.c_i32(16)), m.ty_f4(), 16u);
    ValueId r2 = emit_buf_load(m, b, ptr, 2u, b.binop(Op::Add, off, m.c_i32(32)), m.ty_f4(), 16u);
    ValueId r3 = emit_buf_load(m, b, ptr, 2u, b.binop(Op::Add, off, m.c_i32(48)), m.ty_f4(), 16u);
    ValueId x = b.binop(Op::FMul, r0, splat_scalar(m, b, b.extract_elt(v, 0u), 4u));
    ValueId y = b.binop(Op::FMul, r1, splat_scalar(m, b, b.extract_elt(v, 1u), 4u));
    ValueId z = b.binop(Op::FMul, r2, splat_scalar(m, b, b.extract_elt(v, 2u), 4u));
    ValueId w = b.binop(Op::FMul, r3, splat_scalar(m, b, b.extract_elt(v, 3u), 4u));
    return b.binop(Op::FAdd, b.binop(Op::FAdd, x, y), b.binop(Op::FAdd, z, w));
}

void emit_skinned_xform(FfpVsCtx &c) noexcept {
    ValueId pos4 = c.b.insert_elt(c.raw_pos, c.m.c_float(1.0f), 3u);
    ValueId nrm4 = c.b.insert_elt(c.raw_nrm, c.m.c_float(0.0f), 3u);
    if (c.decl.blend_weights == 0u && !c.decl.indexed_blend) {
        c.view_p = mat4_mul_v4(c.m, c.b, c.vs_u, 2u, static_cast<int32_t>(offsetof(FfpVsUniforms, wv)), pos4);
        c.clip_p = mat4_mul_v4(c.m, c.b, c.vs_u, 2u, static_cast<int32_t>(offsetof(FfpVsUniforms, wvp)), pos4);
        c.view_n = v4_xyz(c.b, mat4_mul_v4(c.m, c.b, c.vs_u, 2u,
                                           static_cast<int32_t>(offsetof(FfpVsUniforms, norm_mat)), nrm4));
        return;
    }
    ValueId pal = ab_load_buf(c.m, c.b, c.ab, kAbVsPalette, 2u);
    uint32_t nmat = c.decl.blend_weights + 1u;
    if (nmat > 4u) nmat = 4u;
    ValueId rem = c.m.c_float(1.0f);
    ValueId acc_p = c.m.c_f4(0.0f, 0.0f, 0.0f, 0.0f);
    ValueId acc_n = c.m.c_f4(0.0f, 0.0f, 0.0f, 0.0f);
    for (uint32_t k = 0u; k < nmat; ++k) {
        ValueId w = (k < c.decl.blend_weights) ? c.b.extract_elt(c.wts, k) : rem;
        if (k < c.decl.blend_weights) rem = c.b.binop(Op::FSub, rem, w);
        ValueId idx = c.m.c_i32(static_cast<int32_t>(k));
        if (c.decl.indexed_blend) {
            ValueId fi = c.b.cast(Op::FPToSI, c.b.extract_elt(c.idxs, k), c.m.ty_i32());
            idx = c.b.binop(Op::And, fi, c.m.c_i32(0xFF));
        }
        ValueId off = c.b.binop(Op::Shl, idx, c.m.c_i32(6));
        ValueId w4 = splat_scalar(c.m, c.b, w, 4u);
        acc_p = c.b.binop(Op::FAdd, acc_p, c.b.binop(Op::FMul, mat4_mul_dyn(c.m, c.b, pal, off, pos4), w4));
        acc_n = c.b.binop(Op::FAdd, acc_n, c.b.binop(Op::FMul, mat4_mul_dyn(c.m, c.b, pal, off, nrm4), w4));
    }
    c.view_p = c.b.insert_elt(acc_p, c.m.c_float(1.0f), 3u);
    c.clip_p = mat4_mul_v4(c.m, c.b, c.vs_u, 2u, static_cast<int32_t>(offsetof(FfpVsUniforms, proj)), c.view_p);
    c.view_n = v4_xyz(c.b, acc_n);
}

struct LightMat {
    ValueId diff, amb, spec, nrm, eye;
};

ValueId pick_mat(FfpVsCtx &c, uint32_t mat_off, uint32_t src_idx) noexcept {
    ValueId mcol = load_vs_f4(c, mat_off);
    if (!c.key.color_vertex) return mcol;
    uint32_t so = static_cast<uint32_t>(offsetof(FfpVsUniforms, color_src) + src_idx * 4u);
    ValueId sel = emit_buf_load(c.m, c.b, c.vs_u, 2u, c.m.c_i32(static_cast<int32_t>(so)), c.m.ty_i32(), 4u);
    ValueId v = c.b.select(c.b.icmp(ICmpPred::Eq, sel, c.m.c_i32(1)), c.vtx_diff, mcol);
    return c.b.select(c.b.icmp(ICmpPred::Eq, sel, c.m.c_i32(2)), c.vtx_spec, v);
}

void emit_one_light(FfpVsCtx &c, uint32_t li, const LightMat &lm) noexcept {
    uint32_t lo = static_cast<uint32_t>(offsetof(FfpVsUniforms, lights) + li * sizeof(FfpLight));
    ValueId ld = load_vs_f4(c, lo + static_cast<uint32_t>(offsetof(FfpLight, diffuse)));
    ValueId ls = load_vs_f4(c, lo + static_cast<uint32_t>(offsetof(FfpLight, specular)));
    ValueId la = load_vs_f4(c, lo + static_cast<uint32_t>(offsetof(FfpLight, ambient)));
    ValueId pt = load_vs_f4(c, lo + static_cast<uint32_t>(offsetof(FfpLight, pos_type)));
    ValueId dr = load_vs_f4(c, lo + static_cast<uint32_t>(offsetof(FfpLight, dir_range)));
    ValueId af = load_vs_f4(c, lo + static_cast<uint32_t>(offsetof(FfpLight, atten_falloff)));
    ValueId sa = load_vs_f4(c, lo + static_cast<uint32_t>(offsetof(FfpLight, spot_angles)));
    ValueId is_dir = c.b.fcmp(FCmpPred::OGt, c.b.extract_elt(pt, 3u), c.m.c_float(2.5f));
    ValueId is_spot = c.b.binop(Op::And, c.b.fcmp(FCmpPred::OGt, c.b.extract_elt(pt, 3u), c.m.c_float(1.5f)),
                                c.b.fcmp(FCmpPred::OLt, c.b.extract_elt(pt, 3u), c.m.c_float(2.5f)));
    ValueId to_l = c.b.binop(Op::FSub, v4_xyz(c.b, pt), v4_xyz(c.b, c.view_p));
    ValueId d2 = fmax_s(c.b, emit_fdot(c.m, c.b, to_l, to_l, 3u), c.m.c_float(1e-12f));
    ValueId inv_d = c.b.call_intrinsic("air.fast_rsqrt.f32", {d2}, c.m.ty_float());
    ValueId dist = c.b.binop(Op::FMul, d2, inv_d);
    ValueId l_pt = c.b.binop(Op::FMul, to_l, splat_scalar(c.m, c.b, inv_d, 3u));
    ValueId l_dir = emit_fneg(c.m, c.b, safe_norm3(c.m, c.b, v4_xyz(c.b, dr)));
    ValueId lvec = c.b.select(is_dir, l_dir, l_pt);
    ValueId denom = c.b.binop(Op::FAdd, c.b.extract_elt(af, 0u),
                              c.b.binop(Op::FMul, dist,
                                        c.b.binop(Op::FAdd, c.b.extract_elt(af, 1u),
                                                  c.b.binop(Op::FMul, c.b.extract_elt(af, 2u), dist))));
    ValueId att = c.b.binop(Op::FDiv, c.m.c_float(1.0f), fmax_s(c.b, denom, c.m.c_float(1e-6f)));
    att = c.b.select(c.b.fcmp(FCmpPred::OLe, dist, c.b.extract_elt(dr, 3u)), att, c.m.c_float(0.0f));
    ValueId rho = emit_fdot(c.m, c.b, emit_fneg(c.m, c.b, l_pt), safe_norm3(c.m, c.b, v4_xyz(c.b, dr)), 3u);
    ValueId span = fmax_s(c.b, c.b.binop(Op::FSub, c.b.extract_elt(sa, 0u), c.b.extract_elt(sa, 1u)),
                          c.m.c_float(1e-5f));
    ValueId sp_t = sat_s(c.m, c.b, c.b.binop(Op::FDiv, c.b.binop(Op::FSub, rho, c.b.extract_elt(sa, 1u)), span));
    ValueId spot = c.b.call_intrinsic("air.fast_powr.f32", {fmax_s(c.b, sp_t, c.m.c_float(1e-6f)),
                                      c.b.extract_elt(af, 3u)}, c.m.ty_float());
    spot = c.b.select(c.b.fcmp(FCmpPred::OLe, rho, c.b.extract_elt(sa, 1u)), c.m.c_float(0.0f), spot);
    att = c.b.select(is_spot, c.b.binop(Op::FMul, att, spot), att);
    att = c.b.select(is_dir, c.m.c_float(1.0f), att);
    ValueId ndl = fmax_s(c.b, emit_fdot(c.m, c.b, lm.nrm, lvec, 3u), c.m.c_float(0.0f));
    ValueId d_term = c.b.binop(Op::FMul, c.b.binop(Op::FAdd, c.b.binop(Op::FMul, lm.amb, la),
                                                   c.b.binop(Op::FMul, c.b.binop(Op::FMul, lm.diff, ld),
                                                             splat_scalar(c.m, c.b, ndl, 4u))),
                               splat_scalar(c.m, c.b, att, 4u));
    c.out_diff = c.b.binop(Op::FAdd, c.out_diff, d_term);
    if (c.key.specular_en) {
        ValueId h = safe_norm3(c.m, c.b, c.b.binop(Op::FAdd, lvec, lm.eye));
        ValueId ndh = fmax_s(c.b, emit_fdot(c.m, c.b, lm.nrm, h, 3u), c.m.c_float(0.0f));
        ValueId pwr = fmax_s(c.b, c.b.extract_elt(lm.spec, 3u), c.m.c_float(1e-4f));
        ValueId sf = c.b.call_intrinsic("air.fast_powr.f32", {fmax_s(c.b, ndh, c.m.c_float(1e-6f)), pwr},
                                        c.m.ty_float());
        sf = c.b.select(c.b.fcmp(FCmpPred::OGt, ndl, c.m.c_float(0.0f)),
                        c.b.binop(Op::FMul, sf, att), c.m.c_float(0.0f));
        c.out_spec = c.b.binop(Op::FAdd, c.out_spec,
                               c.b.binop(Op::FMul, c.b.binop(Op::FMul, lm.spec, ls),
                                         splat_scalar(c.m, c.b, sf, 4u)));
    }
}

void emit_ffp_lighting(FfpVsCtx &c) noexcept {
    if (!c.key.lighting || c.decl.is_rhw) {
        c.out_diff = c.vtx_diff;
        c.out_spec = c.vtx_spec;
        return;
    }
    ValueId md = pick_mat(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, mat_diffuse)), 0u);
    ValueId ma = pick_mat(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, mat_ambient)), 2u);
    ValueId ms = pick_mat(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, mat_specular)), 1u);
    ValueId me = pick_mat(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, mat_emissive)), 3u);
    ValueId ga = load_vs_f4(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, global_ambient)));
    c.out_diff = c.b.binop(Op::FAdd, me, c.b.binop(Op::FMul, ma, ga));
    c.out_spec = c.m.c_f4(0.0f, 0.0f, 0.0f, 0.0f);
    ValueId n = c.key.normalize_n ? safe_norm3(c.m, c.b, c.view_n) : c.view_n;
    ValueId e = c.key.local_viewer
        ? safe_norm3(c.m, c.b, emit_fneg(c.m, c.b, v4_xyz(c.b, c.view_p)))
        : c.m.c_f3(0.0f, 0.0f, -1.0f);
    LightMat lm{md, ma, ms, n, e};
    for (uint32_t i = 0u; i < kMaxLights; ++i) {
        if ((c.key.light_mask & (1u << i)) != 0u) emit_one_light(c, i, lm);
    }
    c.out_diff = c.b.insert_elt(sat_v4(c.m, c.b, c.out_diff), c.b.extract_elt(md, 3u), 3u);
    c.out_spec = sat_v4(c.m, c.b, c.out_spec);
}

} // namespace
} // namespace d3d8::kit
