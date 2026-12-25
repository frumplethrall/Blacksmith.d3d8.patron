/*
 * d3d8.patron/kit_d3d8/p_d3d8_kit_vs11.cpp
 * Table-driven Direct3D 8 vs_1_0 / vs_1_1 bytecode -> native Metal 4 AIR compiler.
 */
#include "p_d3d8_kit_mir.hpp"
#include <array>

namespace d3d8::kit {

struct VsState {
    Module  &m;
    Builder &b;
    ValueId  c_ptr;
    ValueId  r[12];
    ValueId  v[16];
    ValueId  a0;
    ValueId  o_pos, o_fog, o_pts;
    ValueId  o_d[2];
    ValueId  o_t[8];
};

ValueId vs_load_const(VsState &s, uint32_t idx, bool rel) noexcept {
    ValueId ci = s.m.c_i32(static_cast<int32_t>(idx));
    if (rel) {
        ValueId ax = s.b.extract_elt(s.a0, 0u);
        ValueId fl = s.b.air_unary("air.floor.f32", s.b.binop(Op::FAdd, ax, s.m.c_float(0.5f)), true);
        ValueId ai = s.b.cast(Op::FPToSI, fl, s.m.ty_i32());
        ci = s.b.binop(Op::Add, ci, ai);
    }
    ValueId lo = s.b.select(s.b.icmp(ICmpPred::SLt, ci, s.m.c_i32(0)), s.m.c_i32(0), ci);
    ValueId hi = s.b.select(s.b.icmp(ICmpPred::SGt, lo, s.m.c_i32(95)), s.m.c_i32(95), lo);
    return emit_buf_load(s.m, s.b, s.c_ptr, 2u, s.b.binop(Op::Shl, hi, s.m.c_i32(4)), s.m.ty_f4(), 16u);
}

ValueId vs_read_reg(VsState &s, uint32_t tok, uint32_t extra_idx) noexcept {
    uint32_t rtype = (tok >> 28) & 7u;
    uint32_t num = (tok & 0x7FFu) + extra_idx;
    if (rtype == 0u) return s.r[num < 12u ? num : 0u];
    if (rtype == 1u) return s.v[num < 16u ? num : 0u];
    if (rtype == 2u) return vs_load_const(s, num, ((tok >> 13) & 1u) != 0u);
    return s.m.c_f4(0.0f, 0.0f, 0.0f, 1.0f);
}

ValueId vs_read_src(VsState &s, uint32_t tok) noexcept {
    ValueId val = vs_read_reg(s, tok, 0u);
    uint32_t swz = (tok >> 16) & 0xFFu;
    if (swz != 0xE4u) {
        val = s.b.shuffle(val, val, {swz & 3u, (swz >> 2) & 3u, (swz >> 4) & 3u, (swz >> 6) & 3u});
    }
    if (((tok >> 24) & 0xFu) == 1u) val = emit_fneg(s.m, s.b, val);
    return val;
}

ValueId *vs_dst_slot(VsState &s, uint32_t tok) noexcept {
    uint32_t rtype = (tok >> 28) & 7u;
    uint32_t num = tok & 0x7FFu;
    if (rtype == 0u && num < 12u) return &s.r[num];
    if (rtype == 3u) return &s.a0;
    if (rtype == 4u) return (num == 0u) ? &s.o_pos : ((num == 1u) ? &s.o_fog : &s.o_pts);
    if (rtype == 5u && num < 2u) return &s.o_d[num];
    if (rtype == 6u && num < 8u) return &s.o_t[num];
    return nullptr;
}

void vs_write_dst(VsState &s, uint32_t tok, ValueId val) noexcept {
    ValueId *slot = vs_dst_slot(s, tok);
    if (!slot) return;
    uint32_t mask = (tok >> 16) & 0xFu;
    if (mask == 0xFu) {
        *slot = val;
        return;
    }
    ValueId cur = *slot;
    for (uint32_t c = 0u; c < 4u; ++c) {
        if ((mask & (1u << c)) != 0u) cur = s.b.insert_elt(cur, s.b.extract_elt(val, c), c);
    }
    *slot = cur;
}

struct VsInst {
    uint32_t dst, src[3];
};
using VsOpFn = void (*)(VsState &, const VsInst &) noexcept;
void vs_nop(VsState &, const VsInst &) noexcept {}
void vs_mov(VsState &s, const VsInst &in) noexcept { vs_write_dst(s, in.dst, vs_read_src(s, in.src[0])); }
template <Op K>
void vs_bin(VsState &s, const VsInst &in) noexcept {
    vs_write_dst(s, in.dst, s.b.binop(K, vs_read_src(s, in.src[0]), vs_read_src(s, in.src[1])));
}
void vs_mad(VsState &s, const VsInst &in) noexcept {
    ValueId p = s.b.binop(Op::FMul, vs_read_src(s, in.src[0]), vs_read_src(s, in.src[1]));
    vs_write_dst(s, in.dst, s.b.binop(Op::FAdd, p, vs_read_src(s, in.src[2])));
}
void vs_rcp(VsState &s, const VsInst &in) noexcept {
    ValueId r = s.b.binop(Op::FDiv, s.m.c_float(1.0f), s.b.extract_elt(vs_read_src(s, in.src[0]), 0u));
    vs_write_dst(s, in.dst, splat_scalar(s.m, s.b, r, 4u));
}
void vs_rsq(VsState &s, const VsInst &in) noexcept {
    ValueId x = s.b.air_unary("air.fabs.f32", s.b.extract_elt(vs_read_src(s, in.src[0]), 0u), true);
    ValueId r = s.b.air_unary("air.fast_rsqrt.f32", fmax_s(s.b, x, s.m.c_float(1e-30f)), true);
    vs_write_dst(s, in.dst, splat_scalar(s.m, s.b, r, 4u));
}
template <uint32_t N>
void vs_dot(VsState &s, const VsInst &in) noexcept {
    ValueId d = emit_fdot(s.m, s.b, vs_read_src(s, in.src[0]), vs_read_src(s, in.src[1]), N);
    vs_write_dst(s, in.dst, splat_scalar(s.m, s.b, d, 4u));
}
void vs_min(VsState &s, const VsInst &in) noexcept {
    vs_write_dst(s, in.dst, fmin_v4(s.b, vs_read_src(s, in.src[0]), vs_read_src(s, in.src[1])));
}
void vs_max(VsState &s, const VsInst &in) noexcept {
    vs_write_dst(s, in.dst, fmax_v4(s.b, vs_read_src(s, in.src[0]), vs_read_src(s, in.src[1])));
}
template <FCmpPred P>
void vs_cmp(VsState &s, const VsInst &in) noexcept {
    ValueId a = vs_read_src(s, in.src[0]), c = vs_read_src(s, in.src[1]);
    ValueId out = s.m.c_undef(s.m.ty_f4());
    for (uint32_t i = 0u; i < 4u; ++i) {
        ValueId cond = s.b.fcmp(P, s.b.extract_elt(a, i), s.b.extract_elt(c, i));
        out = s.b.insert_elt(out, s.b.select(cond, s.m.c_float(1.0f), s.m.c_float(0.0f)), i);
    }
    vs_write_dst(s, in.dst, out);
}
void vs_exp(VsState &s, const VsInst &in) noexcept {
    ValueId x = s.b.extract_elt(vs_read_src(s, in.src[0]), 0u);
    ValueId fl = s.b.air_unary("air.floor.f32", x, true);
    ValueId efl = s.b.air_unary("air.fast_exp2.f32", fl, true);
    ValueId ex = s.b.air_unary("air.fast_exp2.f32", x, true);
    vs_write_dst(s, in.dst, s.b.make_f4(efl, s.b.binop(Op::FSub, x, fl), ex, s.m.c_float(1.0f)));
}
void vs_log(VsState &s, const VsInst &in) noexcept {
    ValueId x = s.b.air_unary("air.fabs.f32", s.b.extract_elt(vs_read_src(s, in.src[0]), 0u), true);
    ValueId safe = fmax_s(s.b, x, s.m.c_float(1e-30f));
    ValueId lg = s.b.air_unary("air.fast_log2.f32", safe, true);
    ValueId fl = s.b.air_unary("air.floor.f32", lg, true);
    ValueId mant = s.b.binop(Op::FDiv, safe, s.b.air_unary("air.fast_exp2.f32", fl, true));
    vs_write_dst(s, in.dst, s.b.make_f4(fl, mant, lg, s.m.c_float(1.0f)));
}
void vs_lit(VsState &s, const VsInst &in) noexcept {
    ValueId v = vs_read_src(s, in.src[0]);
    ValueId x = s.b.extract_elt(v, 0u), y = s.b.extract_elt(v, 1u), w = s.b.extract_elt(v, 3u);
    ValueId pw = fmin_s(s.b, fmax_s(s.b, w, s.m.c_float(-128.0f)), s.m.c_float(128.0f));
    ValueId sp = s.b.air_binary("air.fast_powr.f32", fmax_s(s.b, y, s.m.c_float(1e-20f)), pw, true);
    ValueId ok = s.b.binop(Op::And, s.b.fcmp(FCmpPred::OGt, x, s.m.c_float(0.0f)),
                           s.b.fcmp(FCmpPred::OGt, y, s.m.c_float(0.0f)));
    vs_write_dst(s, in.dst, s.b.make_f4(s.m.c_float(1.0f), fmax_s(s.b, x, s.m.c_float(0.0f)),
                                        s.b.select(ok, sp, s.m.c_float(0.0f)), s.m.c_float(1.0f)));
}
void vs_dst(VsState &s, const VsInst &in) noexcept {
    ValueId a = vs_read_src(s, in.src[0]), c = vs_read_src(s, in.src[1]);
    ValueId y = s.b.binop(Op::FMul, s.b.extract_elt(a, 1u), s.b.extract_elt(c, 1u));
    vs_write_dst(s, in.dst, s.b.make_f4(s.m.c_float(1.0f), y, s.b.extract_elt(a, 2u), s.b.extract_elt(c, 3u)));
}
void vs_frc(VsState &s, const VsInst &in) noexcept {
    ValueId v = vs_read_src(s, in.src[0]), out = s.m.c_undef(s.m.ty_f4());
    for (uint32_t i = 0u; i < 4u; ++i) {
        ValueId c = s.b.extract_elt(v, i);
        out = s.b.insert_elt(out, s.b.binop(Op::FSub, c, s.b.air_unary("air.floor.f32", c, true)), i);
    }
    vs_write_dst(s, in.dst, out);
}
template <uint32_t Dim, uint32_t Rows>
void vs_mat(VsState &s, const VsInst &in) noexcept {
    ValueId a = vs_read_src(s, in.src[0]), out = s.m.c_f4(0.0f, 0.0f, 0.0f, 1.0f);
    for (uint32_t row = 0u; row < Rows; ++row) {
        out = s.b.insert_elt(out, emit_fdot(s.m, s.b, a, vs_read_reg(s, in.src[1], row), Dim), row);
    }
    vs_write_dst(s, in.dst, out);
}

struct VsOpEntry {
    uint16_t op;
    uint8_t  has_dst;
    uint8_t  num_src;
    VsOpFn   fn;
};

constexpr std::array<VsOpEntry, 26> kVsOps = {{
    {0u, 0u, 0u, &vs_nop}, {1u, 1u, 1u, &vs_mov}, {2u, 1u, 2u, &vs_bin<Op::FAdd>},
    {3u, 1u, 2u, &vs_bin<Op::FSub>}, {4u, 1u, 3u, &vs_mad}, {5u, 1u, 2u, &vs_bin<Op::FMul>},
    {6u, 1u, 1u, &vs_rcp}, {7u, 1u, 1u, &vs_rsq}, {8u, 1u, 2u, &vs_dot<3u>},
    {9u, 1u, 2u, &vs_dot<4u>}, {10u, 1u, 2u, &vs_min}, {11u, 1u, 2u, &vs_max},
    {12u, 1u, 2u, &vs_cmp<FCmpPred::OLt>}, {13u, 1u, 2u, &vs_cmp<FCmpPred::OGe>},
    {14u, 1u, 1u, &vs_exp}, {15u, 1u, 1u, &vs_log}, {16u, 1u, 1u, &vs_lit},
    {17u, 1u, 2u, &vs_dst}, {19u, 1u, 1u, &vs_frc}, {20u, 1u, 2u, &vs_mat<4u, 4u>},
    {21u, 1u, 2u, &vs_mat<4u, 3u>}, {22u, 1u, 2u, &vs_mat<3u, 4u>},
    {23u, 1u, 2u, &vs_mat<3u, 3u>}, {24u, 1u, 2u, &vs_mat<3u, 2u>},
    {78u, 1u, 1u, &vs_exp}, {79u, 1u, 1u, &vs_log},
}};

const VsOpEntry *find_vs_op(uint32_t op) noexcept {
    for (const auto &e : kVsOps) {
        if (e.op == op) return &e;
    }
    return nullptr;
}

bool run_vs_stream(VsState &s, const uint32_t *func, uint32_t dwords) noexcept {
    uint32_t i = 1u;
    while (i < dwords) {
        uint32_t tok = func[i++];
        uint32_t op = tok & 0xFFFFu;
        if (op == 0xFFFFu) return true;
        if (op == 0xFFFEu) {
            uint32_t skip = (tok >> 16) & 0x7FFFu;
            if (skip > dwords - i) return false;
            i += skip;
            continue;
        }
        const VsOpEntry *e = find_vs_op(op);
        if (!e || static_cast<uint32_t>(e->has_dst + e->num_src) > dwords - i) return false;
        VsInst in{0u, {0u, 0u, 0u}};
        if (e->has_dst) in.dst = func[i++];
        for (uint32_t k = 0u; k < e->num_src; ++k) in.src[k] = func[i++];
        e->fn(s, in);
    }
    return false;
}

bool build_vs11_mod(const VtxDeclLayout &decl, const uint32_t *func, uint32_t dwords,
                    uint32_t clip_mask, Module &m) noexcept {
    if (!func || dwords < 2u || (func[0] & 0xFFFF0000u) != 0xFFFE0000u) return false;
    uint32_t ver = func[0] & 0xFFFFu;
    if (ver != 0x0100u && ver != 0x0101u) return false;
    bs_mem::Vec<OutputMeta> outs;
    TypeId ret_ty = make_vs_out_schema(m, clip_mask, false, outs);
    TypeId i8p = m.ty_ptr(m.ty_i8(), 2u);
    FuncId fn = m.add_entry("d3d8_vs11_main", Stage::Vertex, ret_ty,
                            {m.ty_i32(), i8p}, {pm_vid(), pm_argbuf(kDrawArgBufSlot)}, outs);
    Builder b(m, fn);
    ValueId vid = b.param(0u), ab = b.param(1u);
    ValueId vs_u = ab_load_buf(m, b, ab, kAbVsUniforms, 2u);
    ValueId c_ptr = ab_load_buf(m, b, ab, kAbVsConsts, 2u);
    ValueId z4 = m.c_f4(0.0f, 0.0f, 0.0f, 0.0f), w4 = m.c_f4(0.0f, 0.0f, 0.0f, 1.0f);
    VsState st{m, b, c_ptr, {}, {}, z4, w4, m.c_f4(1.0f, 1.0f, 1.0f, 1.0f),
               m.c_f4(1.0f, 1.0f, 1.0f, 1.0f), {m.c_f4(1.0f, 1.0f, 1.0f, 1.0f), z4}, {}};
    for (uint32_t i = 0u; i < 12u; ++i) st.r[i] = z4;
    for (uint32_t i = 0u; i < 8u; ++i) st.o_t[i] = z4;
    for (uint32_t i = 0u; i < 16u; ++i) st.v[i] = emit_pull_vtx_attr(m, b, ab, vs_u, vid, decl.attrs[i]);
    if (!run_vs_stream(st, func, dwords)) return false;
    ValueId out = b.insert_val(m.c_undef(ret_ty), st.o_pos, 0u);
    out = b.insert_val(out, sat_v4(m, b, st.o_d[0]), 1u);
    out = b.insert_val(out, sat_v4(m, b, st.o_d[1]), 2u);
    out = b.insert_val(out, sat_s(m, b, b.extract_elt(st.o_fog, 0u)), 3u);
    for (uint32_t t = 0u; t < 8u; ++t) out = b.insert_val(out, st.o_t[t], 4u + t);
    if (clip_mask != 0u) out = b.insert_val(out, emit_clip_dists(m, b, vs_u, st.o_pos, clip_mask), 12u);
    b.ret(out);
    return true;
}

} // namespace d3d8::kit
