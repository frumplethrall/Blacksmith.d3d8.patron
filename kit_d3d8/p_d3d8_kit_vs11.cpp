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

} // namespace d3d8::kit
