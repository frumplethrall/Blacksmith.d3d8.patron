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

} // namespace
} // namespace d3d8::kit
