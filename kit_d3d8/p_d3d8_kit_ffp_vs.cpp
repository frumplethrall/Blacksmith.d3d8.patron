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

void emit_skinned_xform(FfpVsCtx &c) noexcept {
    ValueId pos4 = c.b.insert_elt(c.raw_pos, c.m.c_float(1.0f), 3u);
    ValueId nrm4 = c.b.insert_elt(c.raw_nrm, c.m.c_float(0.0f), 3u);
    if (c.decl.blend_weights == 0u && !c.decl.indexed_blend) {
        c.view_p = mat4_mul_v4(c.m, c.b, c.vs_u, 2u,
                               c.m.c_i32(static_cast<int32_t>(offsetof(FfpVsUniforms, wv))), pos4);
        c.clip_p = mat4_mul_v4(c.m, c.b, c.vs_u, 2u,
                               c.m.c_i32(static_cast<int32_t>(offsetof(FfpVsUniforms, wvp))), pos4);
        c.view_n = v4_xyz(c.b, mat4_mul_v4(c.m, c.b, c.vs_u, 2u,
                                           c.m.c_i32(static_cast<int32_t>(offsetof(FfpVsUniforms, norm_mat))), nrm4));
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
        acc_p = c.b.binop(Op::FAdd, acc_p, c.b.binop(Op::FMul, mat4_mul_v4(c.m, c.b, pal, 2u, off, pos4), w4));
        acc_n = c.b.binop(Op::FAdd, acc_n, c.b.binop(Op::FMul, mat4_mul_v4(c.m, c.b, pal, 2u, off, nrm4), w4));
    }
    c.view_p = c.b.insert_elt(acc_p, c.m.c_float(1.0f), 3u);
    c.clip_p = mat4_mul_v4(c.m, c.b, c.vs_u, 2u,
                           c.m.c_i32(static_cast<int32_t>(offsetof(FfpVsUniforms, proj))), c.view_p);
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
    ValueId v = mcol;
    if (c.decl.attrs[5u].present) {
        v = c.b.select(c.b.icmp(ICmpPred::Eq, sel, c.m.c_i32(1)), c.vtx_diff, v);
    }
    if (c.decl.attrs[6u].present) {
        v = c.b.select(c.b.icmp(ICmpPred::Eq, sel, c.m.c_i32(2)), c.vtx_spec, v);
    }
    return v;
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
    ValueId inv_d = c.b.air_unary("air.fast_rsqrt.f32", d2, true);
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
    ValueId spot = c.b.air_binary("air.fast_powr.f32", fmax_s(c.b, sp_t, c.m.c_float(1e-6f)),
                                  c.b.extract_elt(af, 3u), true);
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
        ValueId sf = c.b.air_binary("air.fast_powr.f32", fmax_s(c.b, ndh, c.m.c_float(1e-6f)), pwr, true);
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
    ValueId raw_ms = load_vs_f4(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, mat_specular)));
    ValueId ms = c.b.insert_elt(
        pick_mat(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, mat_specular)), 1u),
        c.b.extract_elt(raw_ms, 3u), 3u);
    ValueId me = pick_mat(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, mat_emissive)), 3u);
    ValueId ga = load_vs_f4(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, global_ambient)));
    c.out_diff = c.b.binop(Op::FAdd, me, c.b.binop(Op::FMul, ma, ga));
    c.out_spec = c.m.c_f4(0.0f, 0.0f, 0.0f, 0.0f);
    ValueId n = c.key.normalize_n ? safe_norm3(c.m, c.b, c.view_n) : c.view_n;
    ValueId e = c.key.local_viewer
        ? safe_norm3(c.m, c.b, emit_fneg(c.m, c.b, v4_xyz(c.b, c.view_p)))
        : c.b.make_f3(c.m.c_float(0.0f), c.m.c_float(0.0f), c.m.c_float(-1.0f));
    LightMat lm{md, ma, ms, n, e};
    for (uint32_t i = 0u; i < kMaxLights; ++i) {
        if ((c.key.light_mask & (1u << i)) != 0u) emit_one_light(c, i, lm);
    }
    c.out_diff = c.b.insert_elt(sat_v4(c.m, c.b, c.out_diff), c.b.extract_elt(md, 3u), 3u);
    c.out_spec = sat_v4(c.m, c.b, c.out_spec);
}

ValueId emit_vtx_fog(FfpVsCtx &c) noexcept {
    if (!c.key.fog_en) return c.m.c_float(1.0f);
    if (c.key.vtx_fog_mode == 0u || c.decl.is_rhw) return sat_s(c.m, c.b, c.b.extract_elt(c.out_spec, 3u));
    ValueId fp = load_vs_f4(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, fog_params)));
    ValueId vp3 = v4_xyz(c.b, c.view_p);
    ValueId d2 = fmax_s(c.b, emit_fdot(c.m, c.b, vp3, vp3, 3u), c.m.c_float(1e-12f));
    ValueId rdist = c.b.binop(Op::FMul, d2, c.b.air_unary("air.fast_rsqrt.f32", d2, true));
    ValueId zdist = c.b.air_unary("air.fabs.f32", c.b.extract_elt(c.view_p, 2u), true);
    ValueId d = c.key.range_fog ? rdist : zdist;
    if (c.key.vtx_fog_mode == 3u) {
        ValueId num = c.b.binop(Op::FSub, c.b.extract_elt(fp, 1u), d);
        return sat_s(c.m, c.b, c.b.binop(Op::FMul, num, c.b.extract_elt(fp, 3u)));
    }
    ValueId dd = c.b.binop(Op::FMul, c.b.extract_elt(fp, 2u), d);
    ValueId ex = (c.key.vtx_fog_mode == 2u) ? c.b.binop(Op::FMul, dd, dd) : dd;
    ValueId pw = c.b.binop(Op::FMul, c.m.c_float(-1.44269504f), ex);
    return sat_s(c.m, c.b, c.b.air_unary("air.fast_exp2.f32", pw, true));
}

ValueId emit_point_size(FfpVsCtx &c, ValueId raw_psize) noexcept {
    ValueId pp = load_vs_f4(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, point_params)));
    ValueId sz = c.decl.attrs[4u].present ? c.b.extract_elt(raw_psize, 0u) : c.b.extract_elt(pp, 0u);
    if (c.key.point_scale && !c.decl.is_rhw) {
        ValueId ps = load_vs_f4(c, static_cast<uint32_t>(offsetof(FfpVsUniforms, point_scale)));
        ValueId vp3 = v4_xyz(c.b, c.view_p);
        ValueId d2 = fmax_s(c.b, emit_fdot(c.m, c.b, vp3, vp3, 3u), c.m.c_float(1e-12f));
        ValueId d = c.b.binop(Op::FMul, d2, c.b.air_unary("air.fast_rsqrt.f32", d2, true));
        ValueId den = c.b.binop(Op::FAdd, c.b.extract_elt(ps, 0u),
                                c.b.binop(Op::FMul, d, c.b.binop(Op::FAdd, c.b.extract_elt(ps, 1u),
                                                                 c.b.binop(Op::FMul, c.b.extract_elt(ps, 2u), d))));
        ValueId att = c.b.air_unary("air.fast_rsqrt.f32", fmax_s(c.b, den, c.m.c_float(1e-12f)), true);
        sz = c.b.binop(Op::FMul, c.b.binop(Op::FMul, c.b.extract_elt(ps, 3u), sz), att);
    }
    return fmin_s(c.b, fmax_s(c.b, sz, c.b.extract_elt(pp, 1u)), c.b.extract_elt(pp, 2u));
}

ValueId emit_stage_tc(FfpVsCtx &c, uint32_t s, const ValueId *raw_tc) noexcept {
    const FfpStageKey &st = c.key.stages[s];
    ValueId tc = raw_tc[st.tex_coord_idx & 7u];
    if (st.texgen_mode == 1u) {
        tc = make_v4_3s(c.b, safe_norm3(c.m, c.b, c.view_n), c.m.c_float(1.0f));
    } else if (st.texgen_mode == 2u) {
        tc = make_v4_3s(c.b, v4_xyz(c.b, c.view_p), c.m.c_float(1.0f));
    } else if (st.texgen_mode == 3u) {
        ValueId u = safe_norm3(c.m, c.b, v4_xyz(c.b, c.view_p));
        ValueId n = safe_norm3(c.m, c.b, c.view_n);
        ValueId k = c.b.binop(Op::FMul, c.m.c_float(2.0f), emit_fdot(c.m, c.b, u, n, 3u));
        ValueId r = c.b.binop(Op::FSub, u, c.b.binop(Op::FMul, n, splat_scalar(c.m, c.b, k, 3u)));
        tc = make_v4_3s(c.b, r, c.m.c_float(1.0f));
    }
    if ((st.tex_xform_flags & 0x07u) != 0u) {
        if (st.texgen_mode == 0u) {
            const VtxAttr &ta = c.decl.attrs[7u + (st.tex_coord_idx & 7u)];
            if (ta.present && ta.type == 0u) {
                tc = c.b.make_f4(c.b.extract_elt(tc, 0u), c.m.c_float(1.0f),
                                 c.m.c_float(0.0f), c.m.c_float(0.0f));
            } else if (ta.present && (ta.type == 1u || ta.type == 6u)) {
                tc = c.b.make_f4(c.b.extract_elt(tc, 0u), c.b.extract_elt(tc, 1u),
                                 c.m.c_float(1.0f), c.m.c_float(0.0f));
            }
        }
        int32_t mo = static_cast<int32_t>(offsetof(FfpVsUniforms, tex_mat) + s * 64u);
        tc = mat4_mul_v4(c.m, c.b, c.vs_u, 2u, c.m.c_i32(mo), tc);
    }
    return tc;
}

} // namespace

bool build_ffp_vs_mod(const FfpKey &key, const VtxDeclLayout &decl, Module &m) noexcept {
    bool with_psize = ((key.ffp_flags & kFfpFlagPointList) != 0u) &&
                      (key.point_scale != 0u || key.point_sprite != 0u || decl.attrs[4u].present != 0u);
    bs_mem::Vec<OutputMeta> outs;
    TypeId ret_ty = make_vs_out_schema(m, key.clip_mask, with_psize, outs);
    FuncId fn = m.add_entry("d3d8_ffp_vs_main", Stage::Vertex, ret_ty,
                            {m.ty_i32(), m.ty_ptr(m.ty_i8(), 2u)},
                            {pm_vid(), pm_argbuf(kDrawArgBufSlot)}, outs);
    Builder b(m, fn);
    ValueId vid = b.param(0u);
    ValueId ab = b.param(1u);
    ValueId vs_u = ab_load_buf(m, b, ab, kAbVsUniforms, 2u);
    auto pull = [&](uint32_t r, ValueId def) noexcept {
        return decl.attrs[r].present ? emit_pull_vtx_attr(m, b, ab, vs_u, vid, decl.attrs[r]) : def;
    };
    ValueId z4 = m.c_f4(0.0f, 0.0f, 0.0f, 0.0f);
    ValueId w4 = m.c_f4(1.0f, 1.0f, 1.0f, 1.0f);
    ValueId def_n = b.make_f3(m.c_float(0.0f), m.c_float(0.0f), m.c_float(1.0f));
    FfpVsCtx c{m, b, key, decl, ab, vs_u,
               pull(0u, m.c_f4(0.0f, 0.0f, 0.0f, 1.0f)), pull(3u, m.c_f4(0.0f, 0.0f, 1.0f, 0.0f)),
               pull(1u, z4), pull(2u, z4), z4, z4, def_n,
               pull(5u, w4), pull(6u, m.c_f4(0.0f, 0.0f, 0.0f, 1.0f)), w4, z4};
    if (decl.is_rhw) c.clip_p = emit_rhw_pos(c);
    else emit_skinned_xform(c);
    emit_ffp_lighting(c);
    ValueId raw_tc[kMaxStages];
    for (uint32_t s = 0u; s < kMaxStages; ++s) raw_tc[s] = pull(7u + s, z4);
    ValueId out = b.insert_val(m.c_undef(ret_ty), c.clip_p, 0u);
    out = b.insert_val(out, c.out_diff, 1u);
    out = b.insert_val(out, c.out_spec, 2u);
    out = b.insert_val(out, emit_vtx_fog(c), 3u);
    for (uint32_t s = 0u; s < kMaxStages; ++s) out = b.insert_val(out, emit_stage_tc(c, s, raw_tc), 4u + s);
    uint32_t fld = 12u;
    if (with_psize) out = b.insert_val(out, emit_point_size(c, pull(4u, w4)), fld++);
    if (key.clip_mask != 0u) out = b.insert_val(out, emit_clip_dists(m, b, vs_u, c.clip_p, key.clip_mask), fld);
    b.ret(out);
    return true;
}

} // namespace d3d8::kit
