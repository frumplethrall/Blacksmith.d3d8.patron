/*
 * d3d8.patron/kit_d3d8/p_d3d8_kit_ps1x_tex.cpp
 * Table-driven Direct3D 8 ps_1_1..1_4 texture-addressing AIR lowering:
 * tex/texld, texcoord/texcrd, texkill, texbem/l, texreg2*, texm3x2/3*,
 * texdp3*, and texdepth.
 */
#include "p_d3d8_kit_ps1x.hpp"
#include <array>

namespace d3d8::kit {
namespace {

uint32_t stage_of(uint32_t dst) noexcept {
    uint32_t idx = dst & 7u;
    return idx < 6u ? idx : 0u;
}

uint32_t stage_kind(const FfpKey &tail, uint32_t st) noexcept {
    return st < kMaxStages ? tail.stages[st].tex_kind : 0u;
}

bool op_texcoord(PsState &s, const PsInst &in, const FfpKey &) noexcept {
    if (s.ver_minor >= 4u) {
        ps_write_dst(s, in.dst, ps_read_src(s, in.src[0]), false);
        return true;
    }
    uint32_t st = stage_of(in.dst);
    s.t[st] = sat_v4(s.m, s.b, s.t[st]);
    return true;
}

bool op_texkill(PsState &s, const PsInst &in, const FfpKey &) noexcept {
    ValueId v = ps_read_raw(s, in.dst);
    ValueId z = s.m.c_float(0.0f);
    ValueId k0 = s.b.fcmp(FCmpPred::OLt, s.b.extract_elt(v, 0u), z);
    ValueId k1 = s.b.fcmp(FCmpPred::OLt, s.b.extract_elt(v, 1u), z);
    ValueId k2 = s.b.fcmp(FCmpPred::OLt, s.b.extract_elt(v, 2u), z);
    ValueId kill = s.b.binop(Op::Or, s.b.binop(Op::Or, k0, k1), k2);
    BlockId disc_bb = s.b.new_block();
    BlockId cont_bb = s.b.new_block();
    s.b.cond_br(kill, disc_bb, cont_bb);
    s.b.set_block(disc_bb);
    s.b.discard_fragment();
    s.b.br(cont_bb);
    s.b.set_block(cont_bb);
    return true;
}

bool op_tex(PsState &s, const PsInst &in, const FfpKey &tail) noexcept {
    uint32_t st = stage_of(in.dst);
    if (s.ver_minor >= 4u) {
        ValueId c = ps_read_src(s, in.src[0]);
        ps_write_dst(s, in.dst, ps_sample_stage(s, st, c, stage_kind(tail, st)), false);
        return true;
    }
    s.t[st] = ps_sample_stage(s, st, s.t[st], stage_kind(tail, st));
    return true;
}

template <bool WithLum>
bool op_texbem(PsState &s, const PsInst &in, const FfpKey &tail) noexcept {
    uint32_t st = stage_of(in.dst);
    int32_t bo = static_cast<int32_t>(offsetof(FfpFsUniforms, bump_mat) + st * 16u);
    ValueId bm = emit_buf_load(s.m, s.b, s.fs_u, 2u, s.m.c_i32(bo), s.m.ty_f4(), 16u);
    ValueId d = ps_read_raw(s, in.src[0]);
    ValueId du = s.b.extract_elt(d, 0u);
    ValueId dv = s.b.extract_elt(d, 1u);
    ValueId u = s.b.binop(Op::FAdd, s.b.extract_elt(s.t[st], 0u),
                          s.b.binop(Op::FAdd, s.b.binop(Op::FMul, s.b.extract_elt(bm, 0u), du),
                                    s.b.binop(Op::FMul, s.b.extract_elt(bm, 2u), dv)));
    ValueId v = s.b.binop(Op::FAdd, s.b.extract_elt(s.t[st], 1u),
                          s.b.binop(Op::FAdd, s.b.binop(Op::FMul, s.b.extract_elt(bm, 1u), du),
                                    s.b.binop(Op::FMul, s.b.extract_elt(bm, 3u), dv)));
    ValueId c = s.b.make_f4(u, v, s.m.c_float(0.0f), s.m.c_float(1.0f));
    ValueId smp = ps_sample_stage(s, st, c, stage_kind(tail, st));
    if constexpr (WithLum) {
        int32_t lo = static_cast<int32_t>(offsetof(FfpFsUniforms, bump_lum) + st * 16u);
        ValueId bl = emit_buf_load(s.m, s.b, s.fs_u, 2u, s.m.c_i32(lo), s.m.ty_f4(), 16u);
        ValueId lum = sat_s(s.m, s.b, s.b.binop(Op::FAdd,
            s.b.binop(Op::FMul, s.b.extract_elt(d, 2u), s.b.extract_elt(bl, 0u)),
            s.b.extract_elt(bl, 1u)));
        ValueId rgb = s.b.binop(Op::FMul, smp, splat_scalar(s.m, s.b, lum, 4u));
        smp = s.b.insert_elt(rgb, s.b.extract_elt(smp, 3u), 3u);
    }
    s.t[st] = smp;
    return true;
}

} // namespace
} // namespace d3d8::kit
