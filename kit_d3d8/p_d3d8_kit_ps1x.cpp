/*
 * d3d8.patron/kit_d3d8/p_d3d8_kit_ps1x.cpp
 * Table-driven Direct3D 8 ps_1_1 / ps_1_2 / ps_1_3 / ps_1_4 ALU, modifier,
 * co-issue, and shader entry compiler -> native Metal 4 AIR.
 */
#include "p_d3d8_kit_ps1x.hpp"
#include <array>

namespace d3d8::kit {
namespace {

using SrcModFn = ValueId (*)(PsState &, ValueId) noexcept;

ValueId mod_none(PsState &, ValueId v) noexcept { return v; }
ValueId mod_neg(PsState &s, ValueId v) noexcept { return emit_fneg(s.m, s.b, v); }
ValueId mod_bias(PsState &s, ValueId v) noexcept {
    return s.b.binop(Op::FSub, v, s.m.c_f4(0.5f, 0.5f, 0.5f, 0.5f));
}
ValueId mod_biasneg(PsState &s, ValueId v) noexcept { return mod_neg(s, mod_bias(s, v)); }
ValueId mod_sign(PsState &s, ValueId v) noexcept {
    return s.b.binop(Op::FMul, mod_bias(s, v), s.m.c_f4(2.0f, 2.0f, 2.0f, 2.0f));
}
ValueId mod_signneg(PsState &s, ValueId v) noexcept { return mod_neg(s, mod_sign(s, v)); }
ValueId mod_comp(PsState &s, ValueId v) noexcept {
    return s.b.binop(Op::FSub, s.m.c_f4(1.0f, 1.0f, 1.0f, 1.0f), v);
}
ValueId mod_x2(PsState &s, ValueId v) noexcept {
    return s.b.binop(Op::FMul, v, s.m.c_f4(2.0f, 2.0f, 2.0f, 2.0f));
}
ValueId mod_x2neg(PsState &s, ValueId v) noexcept { return mod_neg(s, mod_x2(s, v)); }
ValueId mod_div(PsState &s, ValueId v, uint32_t lane) noexcept {
    ValueId d = s.b.extract_elt(v, lane);
    ValueId ok = s.b.fcmp(FCmpPred::ONe, d, s.m.c_float(0.0f));
    ValueId inv = s.b.select(ok, s.b.binop(Op::FDiv, s.m.c_float(1.0f), d), s.m.c_float(1.0f));
    return s.b.binop(Op::FMul, v, splat_scalar(s.m, s.b, inv, 4u));
}
ValueId mod_dz(PsState &s, ValueId v) noexcept { return mod_div(s, v, 2u); }
ValueId mod_dw(PsState &s, ValueId v) noexcept { return mod_div(s, v, 3u); }

constexpr std::array<SrcModFn, 11> kSrcMods = {
    &mod_none, &mod_neg, &mod_bias, &mod_biasneg, &mod_sign, &mod_signneg,
    &mod_comp, &mod_x2, &mod_x2neg, &mod_dz, &mod_dw,
};

constexpr std::array<float, 16> kDstScale = {
    1.0f, 2.0f, 4.0f, 8.0f, 1.0f, 1.0f, 1.0f, 1.0f,
    1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.125f, 0.25f, 0.5f,
};

void commit_dst(PsState &s, uint32_t tok, ValueId val) noexcept {
    uint32_t rtype = (tok >> 28) & 7u;
    uint32_t num = tok & 0x7FFu;
    ValueId *slot = (rtype == 0u && num < 6u) ? &s.r[num]
                  : ((rtype == 3u && num < 6u) ? &s.t[num] : nullptr);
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

} // namespace

ValueId ps_read_raw(PsState &s, uint32_t tok) noexcept {
    uint32_t rtype = (tok >> 28) & 7u;
    uint32_t num = tok & 0x7FFu;
    if (rtype == 0u) return s.r[num < 6u ? num : 0u];
    if (rtype == 1u) return s.v[num < 2u ? num : 0u];
    if (rtype == 2u) {
        uint32_t ci = num < 8u ? num : 0u;
        if (s.has_def[ci]) return s.c_def[ci];
        return emit_buf_load(s.m, s.b, s.c_ptr, 2u, s.m.c_i32(static_cast<int32_t>(ci * 16u)),
                             s.m.ty_f4(), 16u);
    }
    if (rtype == 3u) return s.t[num < 6u ? num : 0u];
    return s.m.c_f4(0.0f, 0.0f, 0.0f, 0.0f);
}

ValueId ps_read_src(PsState &s, uint32_t tok) noexcept {
    ValueId v = ps_read_raw(s, tok);
    uint32_t swz = (tok >> 16) & 0xFFu;
    if (swz != 0xE4u) {
        v = s.b.shuffle(v, v, {swz & 3u, (swz >> 2) & 3u, (swz >> 4) & 3u, (swz >> 6) & 3u});
    }
    uint32_t mod = (tok >> 24) & 0xFu;
    return (mod < kSrcMods.size()) ? kSrcMods[mod](s, v) : v;
}

void ps_flush_pending(PsState &s) noexcept {
    if (!s.has_pending) return;
    commit_dst(s, s.pending_dst, s.pending_val);
    s.has_pending = false;
}

void ps_write_dst(PsState &s, uint32_t tok, ValueId val, bool defer) noexcept {
    float sc = kDstScale[(tok >> 24) & 0xFu];
    if (sc != 1.0f) val = s.b.binop(Op::FMul, val, s.m.c_f4(sc, sc, sc, sc));
    if (((tok >> 20) & 0xFu) == 1u) val = sat_v4(s.m, s.b, val);
    if (defer) {
        s.pending_dst = tok;
        s.pending_val = val;
        s.has_pending = true;
    } else {
        commit_dst(s, tok, val);
    }
}

} // namespace d3d8::kit
