/*
 * d3d8.patron/kit_d3d8/p_d3d8_kit_ffp_fs.cpp
 * Table-driven Direct3D 8 fixed-function pixel pipeline AIR generator:
 * 8-stage texture cascade, 6-source D3DTA_* table, 25-op D3DTEXTUREOP table,
 * bump-env mapping, specular add, table/vertex fog, and alpha test.
 */
#include "p_d3d8_kit_mir.hpp"
#include <array>

namespace d3d8::kit {
namespace {

struct FfpFsCtx {
    Module       &m;
    Builder      &b;
    const FfpKey &key;
    ValueId       ab, fs_u;
    ValueId       diff, spec, cur, tmp, tfac, tex;
    ValueId       a0, a1, a2;
    ValueId       bump_du, bump_dv, bump_lum, pt_uv;
    uint32_t      stage;
    bool          has_bump, has_bump_lum;
};

ValueId sample_ffp_stage(FfpFsCtx &c, uint32_t s, ValueId tc) noexcept {
    const FfpStageKey &st = c.key.stages[s];
    ValueId uv = tc;
    if (c.key.point_sprite && s == 0u) {
        uv = c.b.make_f4(c.b.extract_elt(c.pt_uv, 0u), c.b.extract_elt(c.pt_uv, 1u),
                         c.m.c_float(0.0f), c.m.c_float(1.0f));
    } else if ((st.tex_xform_flags & 0x80u) != 0u) {
        uint32_t dl = (st.tex_xform_flags & 0x07u) == 3u ? 2u : 3u;
        ValueId q = c.b.extract_elt(uv, dl);
        ValueId sq = c.b.select(c.b.fcmp(FCmpPred::OEq, q, c.m.c_float(0.0f)), c.m.c_float(1.0f), q);
        uv = c.b.binop(Op::FDiv, uv, splat_scalar(c.m, c.b, sq, 4u));
    }
    if (c.has_bump) {
        int32_t bo = static_cast<int32_t>(offsetof(FfpFsUniforms, bump_mat) + s * 16u);
        ValueId bm = emit_buf_load(c.m, c.b, c.fs_u, 2u, c.m.c_i32(bo), c.m.ty_f4(), 16u);
        ValueId u = c.b.binop(Op::FAdd, c.b.extract_elt(uv, 0u),
                              c.b.binop(Op::FAdd, c.b.binop(Op::FMul, c.b.extract_elt(bm, 0u), c.bump_du),
                                        c.b.binop(Op::FMul, c.b.extract_elt(bm, 2u), c.bump_dv)));
        ValueId v = c.b.binop(Op::FAdd, c.b.extract_elt(uv, 1u),
                              c.b.binop(Op::FAdd, c.b.binop(Op::FMul, c.b.extract_elt(bm, 1u), c.bump_du),
                                        c.b.binop(Op::FMul, c.b.extract_elt(bm, 3u), c.bump_dv)));
        uv = c.b.make_f4(u, v, c.b.extract_elt(uv, 2u), c.b.extract_elt(uv, 3u));
    }
    ValueId smp = ab_load_smp(c.m, c.b, c.ab, kAbSamplerBase + s);
    ValueId col;
    if (st.tex_kind == 1u) {
        col = c.b.sample_cube(ab_load_texcube(c.m, c.b, c.ab, kAbTexCubeBase + s), smp, v4_xyz(c.b, uv));
    } else if (st.tex_kind == 2u) {
        col = c.b.sample_3d(ab_load_tex3d(c.m, c.b, c.ab, kAbTex3dBase + s), smp, v4_xyz(c.b, uv));
    } else {
        col = c.b.sample_2d_ext(ab_load_tex2d(c.m, c.b, c.ab, kAbTex2dBase + s), smp, v4_xy(c.b, uv),
                                ValueId{}, ValueId{}, ValueId{});
    }
    if (c.has_bump && c.has_bump_lum) {
        int32_t lo = static_cast<int32_t>(offsetof(FfpFsUniforms, bump_lum) + s * 16u);
        ValueId bl = emit_buf_load(c.m, c.b, c.fs_u, 2u, c.m.c_i32(lo), c.m.ty_f4(), 16u);
        ValueId lum = sat_s(c.m, c.b, c.b.binop(Op::FAdd,
            c.b.binop(Op::FMul, c.bump_lum, c.b.extract_elt(bl, 0u)), c.b.extract_elt(bl, 1u)));
        col = c.b.insert_elt(c.b.binop(Op::FMul, col, splat_scalar(c.m, c.b, lum, 4u)),
                             c.b.extract_elt(col, 3u), 3u);
    }
    c.has_bump = false;
    c.has_bump_lum = false;
    return col;
}

ValueId fetch_ta(FfpFsCtx &c, uint8_t ta) noexcept {
    ValueId srcs[6] = {c.diff, c.cur, c.tex, c.tfac, c.spec, c.tmp};
    uint32_t sel = ta & 0x0Fu;
    ValueId v = srcs[sel < 6u ? sel : 1u];
    if ((ta & 0x10u) != 0u) v = c.b.binop(Op::FSub, c.m.c_f4(1.0f, 1.0f, 1.0f, 1.0f), v);
    if ((ta & 0x20u) != 0u) v = splat_scalar(c.m, c.b, c.b.extract_elt(v, 3u), 4u);
    return v;
}

using TexOpFn = ValueId (*)(FfpFsCtx &) noexcept;

ValueId op_sel1(FfpFsCtx &c) noexcept { return c.a1; }
ValueId op_sel2(FfpFsCtx &c) noexcept { return c.a2; }
template <int Scale>
ValueId op_mod(FfpFsCtx &c) noexcept {
    ValueId r = c.b.binop(Op::FMul, c.a1, c.a2);
    if constexpr (Scale > 1) {
        float s = static_cast<float>(Scale);
        r = sat_v4(c.m, c.b, c.b.binop(Op::FMul, r, c.m.c_f4(s, s, s, s)));
    }
    return r;
}
template <int Mode>
ValueId op_addsub(FfpFsCtx &c) noexcept {
    ValueId half = c.m.c_f4(0.5f, 0.5f, 0.5f, 0.5f);
    if constexpr (Mode == 0) return sat_v4(c.m, c.b, c.b.binop(Op::FAdd, c.a1, c.a2));
    if constexpr (Mode == 1) return sat_v4(c.m, c.b, c.b.binop(Op::FSub, c.b.binop(Op::FAdd, c.a1, c.a2), half));
    if constexpr (Mode == 2) {
        ValueId s = c.b.binop(Op::FSub, c.b.binop(Op::FAdd, c.a1, c.a2), half);
        return sat_v4(c.m, c.b, c.b.binop(Op::FMul, s, c.m.c_f4(2.0f, 2.0f, 2.0f, 2.0f)));
    }
    if constexpr (Mode == 3) return sat_v4(c.m, c.b, c.b.binop(Op::FSub, c.a1, c.a2));
    ValueId sum = c.b.binop(Op::FAdd, c.a1, c.a2);
    return sat_v4(c.m, c.b, c.b.binop(Op::FSub, sum, c.b.binop(Op::FMul, c.a1, c.a2)));
}
template <int Src>
ValueId op_blend_a(FfpFsCtx &c) noexcept {
    ValueId v = (Src == 0) ? c.diff : (Src == 1) ? c.tex : (Src == 2) ? c.tfac : c.cur;
    ValueId a = splat_scalar(c.m, c.b, c.b.extract_elt(v, 3u), 4u);
    if constexpr (Src == 4) {
        ValueId inv = c.b.binop(Op::FSub, c.m.c_f4(1.0f, 1.0f, 1.0f, 1.0f),
                                splat_scalar(c.m, c.b, c.b.extract_elt(c.tex, 3u), 4u));
        return sat_v4(c.m, c.b, c.b.binop(Op::FAdd, c.a1, c.b.binop(Op::FMul, c.a2, inv)));
    }
    return mix_v4(c.m, c.b, c.a2, c.a1, a);
}
template <bool Inv, bool ColorMul>
ValueId op_mod_add(FfpFsCtx &c) noexcept {
    ValueId one = c.m.c_f4(1.0f, 1.0f, 1.0f, 1.0f);
    ValueId a1a = splat_scalar(c.m, c.b, c.b.extract_elt(c.a1, 3u), 4u);
    if constexpr (!ColorMul) {
        ValueId f = Inv ? c.b.binop(Op::FSub, one, a1a) : a1a;
        return sat_v4(c.m, c.b, c.b.binop(Op::FAdd, c.a1, c.b.binop(Op::FMul, f, c.a2)));
    }
    ValueId f = Inv ? c.b.binop(Op::FSub, one, c.a1) : c.a1;
    return sat_v4(c.m, c.b, c.b.binop(Op::FAdd, c.b.binop(Op::FMul, f, c.a2), a1a));
}
template <bool Lum>
ValueId op_bump(FfpFsCtx &c) noexcept {
    c.bump_du = c.b.extract_elt(c.tex, 0u);
    c.bump_dv = c.b.extract_elt(c.tex, 1u);
    c.bump_lum = c.b.extract_elt(c.tex, 2u);
    c.has_bump = true;
    c.has_bump_lum = Lum;
    return c.cur;
}
ValueId op_dot3(FfpFsCtx &c) noexcept {
    ValueId half = c.m.c_f4(0.5f, 0.5f, 0.5f, 0.5f);
    ValueId p1 = v4_xyz(c.b, c.b.binop(Op::FSub, c.a1, half));
    ValueId p2 = v4_xyz(c.b, c.b.binop(Op::FSub, c.a2, half));
    ValueId d = sat_s(c.m, c.b, c.b.binop(Op::FMul, c.m.c_float(4.0f), emit_fdot(c.m, c.b, p1, p2, 3u)));
    return splat_scalar(c.m, c.b, d, 4u);
}
ValueId op_mad(FfpFsCtx &c) noexcept {
    return sat_v4(c.m, c.b, c.b.binop(Op::FAdd, c.a0, c.b.binop(Op::FMul, c.a1, c.a2)));
}
ValueId op_lerp(FfpFsCtx &c) noexcept { return mix_v4(c.m, c.b, c.a2, c.a1, c.a0); }

constexpr std::array<TexOpFn, 27> kTexOps = {
    &op_sel1, &op_sel1, &op_sel1, &op_sel2, &op_mod<1>, &op_mod<2>, &op_mod<4>,
    &op_addsub<0>, &op_addsub<1>, &op_addsub<2>, &op_addsub<3>, &op_addsub<4>,
    &op_blend_a<0>, &op_blend_a<1>, &op_blend_a<2>, &op_blend_a<4>, &op_blend_a<3>,
    &op_mod<1>, &op_mod_add<false, false>, &op_mod_add<false, true>,
    &op_mod_add<true, false>, &op_mod_add<true, true>, &op_bump<false>, &op_bump<true>,
    &op_dot3, &op_mad, &op_lerp,
};

} // namespace
} // namespace d3d8::kit
