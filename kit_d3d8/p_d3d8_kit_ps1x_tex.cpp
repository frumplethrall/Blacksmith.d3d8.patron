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

ValueId emit_depth_div(PsState &s, ValueId num, ValueId den) noexcept {
    ValueId eq0 = s.b.fcmp(FCmpPred::OEq, den, s.m.c_float(0.0f));
    ValueId safe = s.b.select(eq0, s.m.c_float(1.0f), den);
    ValueId ratio = sat_s(s.m, s.b, s.b.binop(Op::FDiv, num, safe));
    return s.b.select(eq0, s.m.c_float(1.0f), ratio);
}

template <uint32_t L0, uint32_t L1, uint32_t L2>
bool op_texreg2(PsState &s, const PsInst &in, const FfpKey &tail) noexcept {
    uint32_t st = stage_of(in.dst);
    ValueId v = ps_read_raw(s, in.src[0]);
    ValueId z = (L2 < 4u) ? s.b.extract_elt(v, L2) : s.m.c_float(0.0f);
    ValueId c = s.b.make_f4(s.b.extract_elt(v, L0), s.b.extract_elt(v, L1), z, s.m.c_float(1.0f));
    s.t[st] = ps_sample_stage(s, st, c, stage_kind(tail, st));
    return true;
}

ValueId m3_row_dot(PsState &s, const PsInst &in) noexcept {
    uint32_t st = stage_of(in.dst);
    return emit_fdot(s.m, s.b, v4_xyz(s.b, s.t[st]), v4_xyz(s.b, ps_read_src(s, in.src[0])), 3u);
}

bool op_m3x2_pad(PsState &s, const PsInst &in, const FfpKey &) noexcept {
    s.m3_dot[0] = m3_row_dot(s, in);
    s.m3_count = 1u;
    return true;
}

bool op_m3x2_tex(PsState &s, const PsInst &in, const FfpKey &tail) noexcept {
    uint32_t st = stage_of(in.dst);
    ValueId c = s.b.make_f4(s.m3_dot[0], m3_row_dot(s, in), s.m.c_float(0.0f), s.m.c_float(1.0f));
    s.t[st] = ps_sample_stage(s, st, c, stage_kind(tail, st));
    s.m3_count = 0u;
    return true;
}

bool op_m3x2_depth(PsState &s, const PsInst &in, const FfpKey &) noexcept {
    s.depth_out = emit_depth_div(s, s.m3_dot[0], m3_row_dot(s, in));
    s.m3_count = 0u;
    return true;
}

bool op_m3x3_pad(PsState &s, const PsInst &in, const FfpKey &) noexcept {
    uint32_t idx = s.m3_count < 2u ? s.m3_count : 1u;
    s.m3_dot[idx] = m3_row_dot(s, in);
    if (s.m3_count < 2u) ++s.m3_count;
    return true;
}

template <bool Sample>
bool op_m3x3_out(PsState &s, const PsInst &in, const FfpKey &tail) noexcept {
    uint32_t st = stage_of(in.dst);
    ValueId c = s.b.make_f4(s.m3_dot[0], s.m3_dot[1], m3_row_dot(s, in), s.m.c_float(1.0f));
    s.t[st] = Sample ? ps_sample_stage(s, st, c, stage_kind(tail, st)) : c;
    s.m3_count = 0u;
    return true;
}

template <bool UseVSpec>
bool op_m3x3_spec(PsState &s, const PsInst &in, const FfpKey &tail) noexcept {
    uint32_t st = stage_of(in.dst);
    ValueId n = s.b.make_f3(s.m3_dot[0], s.m3_dot[1], m3_row_dot(s, in));
    ValueId e = UseVSpec
        ? s.b.make_f3(s.b.extract_elt(s.t[st >= 2u ? st - 2u : 0u], 3u),
                      s.b.extract_elt(s.t[st >= 1u ? st - 1u : 0u], 3u),
                      s.b.extract_elt(s.t[st], 3u))
        : v4_xyz(s.b, ps_read_src(s, in.src[1]));
    ValueId nn = fmax_s(s.b, emit_fdot(s.m, s.b, n, n, 3u), s.m.c_float(1e-6f));
    ValueId k = s.b.binop(Op::FMul, s.m.c_float(2.0f),
                          s.b.binop(Op::FDiv, emit_fdot(s.m, s.b, n, e, 3u), nn));
    ValueId r = s.b.binop(Op::FSub, s.b.binop(Op::FMul, n, splat_scalar(s.m, s.b, k, 3u)), e);
    s.t[st] = ps_sample_stage(s, st, make_v4_3s(s.b, r, s.m.c_float(1.0f)), stage_kind(tail, st));
    s.m3_count = 0u;
    return true;
}

template <bool Sample>
bool op_texdp3(PsState &s, const PsInst &in, const FfpKey &tail) noexcept {
    uint32_t st = stage_of(in.dst);
    ValueId d = m3_row_dot(s, in);
    if constexpr (Sample) {
        ValueId c = s.b.make_f4(d, s.m.c_float(0.0f), s.m.c_float(0.0f), s.m.c_float(1.0f));
        s.t[st] = ps_sample_stage(s, st, c, stage_kind(tail, st));
    } else {
        s.t[st] = splat_scalar(s.m, s.b, d, 4u);
    }
    return true;
}

bool op_texdepth(PsState &s, const PsInst &in, const FfpKey &) noexcept {
    ValueId v = ps_read_raw(s, in.dst);
    s.depth_out = emit_depth_div(s, s.b.extract_elt(v, 0u), s.b.extract_elt(v, 1u));
    return true;
}

using PsTexFn = bool (*)(PsState &, const PsInst &, const FfpKey &) noexcept;

struct PsTexEntry {
    uint16_t op;
    uint8_t  src_13, src_14;
    PsTexFn  fn;
};

constexpr std::array<PsTexEntry, 20> kPsTexOps = {{
    {64u, 0u, 1u, &op_texcoord},           {65u, 0u, 0u, &op_texkill},
    {66u, 0u, 1u, &op_tex},                {67u, 1u, 1u, &op_texbem<false>},
    {68u, 1u, 1u, &op_texbem<true>},       {69u, 1u, 1u, &op_texreg2<3u, 0u, 4u>},
    {70u, 1u, 1u, &op_texreg2<1u, 2u, 4u>},{71u, 1u, 1u, &op_m3x2_pad},
    {72u, 1u, 1u, &op_m3x2_tex},           {73u, 1u, 1u, &op_m3x3_pad},
    {74u, 1u, 1u, &op_m3x3_out<true>},     {75u, 1u, 1u, &op_m3x3_out<false>},
    {76u, 2u, 2u, &op_m3x3_spec<false>},   {77u, 1u, 1u, &op_m3x3_spec<true>},
    {82u, 1u, 1u, &op_texreg2<0u, 1u, 2u>},{83u, 1u, 1u, &op_texdp3<true>},
    {84u, 1u, 1u, &op_m3x2_depth},         {85u, 1u, 1u, &op_texdp3<false>},
    {86u, 1u, 1u, &op_m3x3_out<false>},    {87u, 0u, 0u, &op_texdepth},
}};

const PsTexEntry *find_ps_tex(uint32_t op) noexcept {
    for (const auto &e : kPsTexOps) {
        if (e.op == op) return &e;
    }
    return nullptr;
}

} // namespace

int ps_tex_op_arity(uint32_t op, uint32_t ver_minor, uint8_t &has_dst, uint8_t &num_src) noexcept {
    const PsTexEntry *e = find_ps_tex(op);
    if (!e) return 0;
    has_dst = 1u;
    num_src = (ver_minor >= 4u) ? e->src_14 : e->src_13;
    return 1;
}

bool ps_try_tex_op(PsState &s, const PsInst &in, const FfpKey &tail) noexcept {
    const PsTexEntry *e = find_ps_tex(in.op);
    return e ? e->fn(s, in, tail) : false;
}

} // namespace d3d8::kit
