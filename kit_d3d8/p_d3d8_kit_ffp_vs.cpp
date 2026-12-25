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

} // namespace
} // namespace d3d8::kit
