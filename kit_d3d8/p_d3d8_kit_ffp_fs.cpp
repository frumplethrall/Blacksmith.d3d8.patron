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
        col = c.b.sample_cube(ab_load_texcube(c.m, c.b, c.ab, kAbTexCubeBase + s), smp,
                              v4_xyz(c.b, uv), ValueId{}, ValueId{});
    } else if (st.tex_kind == 2u) {
        col = c.b.sample_3d(ab_load_tex3d(c.m, c.b, c.ab, kAbTex3dBase + s), smp,
                            v4_xyz(c.b, uv), ValueId{}, ValueId{});
    } else {
        col = c.b.sample_2d_ext(ab_load_tex2d(c.m, c.b, c.ab, kAbTex2dBase + s), smp,
                                v4_xy(c.b, uv), ValueId{}, false, ValueId{}, ValueId{});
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

bool arg_is_tex(uint8_t a) noexcept {
    return (a & 0x0Fu) == 2u;
}

bool stage_uses_tex(const FfpStageKey &st) noexcept {
    uint8_t co = st.color_op;
    uint8_t ao = st.alpha_op;
    return arg_is_tex(st.color_arg1) || arg_is_tex(st.color_arg2) || arg_is_tex(st.color_arg0) ||
           arg_is_tex(st.alpha_arg1) || arg_is_tex(st.alpha_arg2) || arg_is_tex(st.alpha_arg0) ||
           co == 13u || co == 15u || co == 22u || co == 23u || ao == 13u || ao == 15u;
}

ValueId emit_table_fog(FfpFsCtx &c, ValueId fpos, ValueId vtx_fog) noexcept {
    if (!c.key.fog_en || c.key.tbl_fog_mode == 0u) return vtx_fog;
    ValueId fa = emit_buf_load(c.m, c.b, c.fs_u, 2u,
                               c.m.c_i32(static_cast<int32_t>(offsetof(FfpFsUniforms, fog_alpha))),
                               c.m.ty_f4(), 16u);
    ValueId z = c.b.extract_elt(fpos, 2u);
    if (c.key.tbl_fog_mode == 3u) {
        ValueId span = fmax_s(c.b, c.b.binop(Op::FSub, c.b.extract_elt(fa, 1u), c.b.extract_elt(fa, 0u)),
                              c.m.c_float(1e-6f));
        return sat_s(c.m, c.b, c.b.binop(Op::FDiv, c.b.binop(Op::FSub, c.b.extract_elt(fa, 1u), z), span));
    }
    ValueId dz = c.b.binop(Op::FMul, c.b.extract_elt(fa, 2u), z);
    ValueId ex = (c.key.tbl_fog_mode == 2u) ? c.b.binop(Op::FMul, dz, dz) : dz;
    ValueId pw = c.b.binop(Op::FMul, c.m.c_float(-1.44269504f), ex);
    return sat_s(c.m, c.b, c.b.air_unary("air.fast_exp2.f32", pw, true));
}

} // namespace

bool build_ffp_fs_mod(const FfpKey &key, Module &m) noexcept {
    Interp ci = key.flat_shade ? Interp::Flat : Interp::Perspective;
    static constexpr const char *kTcSem[8] = {
        "user(locn3)", "user(locn4)", "user(locn5)", "user(locn6)",
        "user(locn7)", "user(locn8)", "user(locn9)", "user(locn10)",
    };
    bs_mem::Vec<TypeId> ptys{m.ty_ptr(m.ty_i8(), 2u), m.ty_f4(), m.ty_f4(), m.ty_float()};
    bs_mem::Vec<ParamMeta> pmeta{pm_argbuf(kDrawArgBufSlot),
        pm_frag_in("user(locn0)", "float4", "diff", ci),
        pm_frag_in("user(locn1)", "float4", "spec", ci),
        pm_frag_in("user(locn2)", "float", "fog")};
    for (uint32_t s = 0u; s < kMaxStages; ++s) {
        ptys.push_back(m.ty_f4());
        pmeta.push_back(pm_frag_in(kTcSem[s], "float4", "tc"));
    }
    uint32_t pt_idx = 0u;
    uint32_t fp_idx = 0u;
    if (key.point_sprite) {
        pt_idx = static_cast<uint32_t>(ptys.size());
        ptys.push_back(m.ty_f2());
        pmeta.push_back(pm_point_coord());
    }
    if (key.fog_en && key.tbl_fog_mode != 0u) {
        fp_idx = static_cast<uint32_t>(ptys.size());
        ptys.push_back(m.ty_f4());
        pmeta.push_back(pm_frag_pos());
    }
    FuncId fn = m.add_entry("d3d8_ffp_fs_main", Stage::Fragment, m.ty_f4(), ptys, pmeta, {om_rt(0u)});
    Builder b(m, fn);
    ValueId ab = b.param(0u);
    ValueId fs_u = ab_load_buf(m, b, ab, kAbFsUniforms, 2u);
    ValueId tfac = emit_buf_load(m, b, fs_u, 2u, m.c_i32(0), m.ty_f4(), 16u);
    ValueId z = m.c_float(0.0f);
    ValueId z4 = m.c_f4(0.0f, 0.0f, 0.0f, 0.0f);
    ValueId w4 = m.c_f4(1.0f, 1.0f, 1.0f, 1.0f);
    FfpFsCtx c{m, b, key, ab, fs_u, b.param(1u), b.param(2u), b.param(1u), z4, tfac, w4,
               z4, z4, z4, z, z, z, pt_idx ? b.param(pt_idx) : b.make_f2(z, z), 0u, false, false};
    uint32_t nst = key.stage_count < kMaxStages ? key.stage_count : kMaxStages;
    for (uint32_t s = 0u; s < nst; ++s) {
        const FfpStageKey &st = key.stages[s];
        if (st.color_op <= 1u || st.color_op >= kTexOps.size()) break;
        c.stage = s;
        if (stage_uses_tex(st)) c.tex = sample_ffp_stage(c, s, b.param(4u + s));
        c.a0 = fetch_ta(c, st.color_arg0);
        c.a1 = fetch_ta(c, st.color_arg1);
        c.a2 = fetch_ta(c, st.color_arg2);
        ValueId res = kTexOps[st.color_op](c);
        if (st.alpha_op >= 2u && st.alpha_op < kTexOps.size()) {
            c.a0 = fetch_ta(c, st.alpha_arg0);
            c.a1 = fetch_ta(c, st.alpha_arg1);
            c.a2 = fetch_ta(c, st.alpha_arg2);
            res = b.insert_elt(res, b.extract_elt(kTexOps[st.alpha_op](c), 3u), 3u);
        }
        if (st.result_to_temp) c.tmp = res;
        else c.cur = res;
    }
    ValueId col = c.cur;
    if (key.specular_en) {
        ValueId sum = sat_v4(m, b, b.binop(Op::FAdd, col, c.spec));
        col = b.insert_elt(sum, b.extract_elt(col, 3u), 3u);
    }
    ValueId fog_v = fp_idx ? emit_table_fog(c, b.param(fp_idx), b.param(3u)) : b.param(3u);
    b.ret(emit_fs_tail(m, b, fs_u, col, fog_v, key));
    return true;
}

} // namespace d3d8::kit
