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

ValueId ps_sample_stage(PsState &s, uint32_t stage, ValueId coord, uint32_t tex_kind) noexcept {
    if (stage >= kMaxStages) return s.m.c_f4(0.0f, 0.0f, 0.0f, 1.0f);
    ValueId smp = ab_load_smp(s.m, s.b, s.ab, kAbSamplerBase + stage);
    ValueId none{};
    if (tex_kind == P_D3D8_TEX_KIND_CUBE) {
        ValueId tex = ab_load_texcube(s.m, s.b, s.ab, kAbTexCubeBase + stage);
        return s.b.sample_cube(tex, smp, v4_xyz(s.b, coord), none, none);
    }
    if (tex_kind == P_D3D8_TEX_KIND_VOLUME) {
        ValueId tex = ab_load_tex3d(s.m, s.b, s.ab, kAbTex3dBase + stage);
        return s.b.sample_3d(tex, smp, v4_xyz(s.b, coord), none, none);
    }
    ValueId tex = ab_load_tex2d(s.m, s.b, s.ab, kAbTex2dBase + stage);
    return s.b.sample_2d_ext(tex, smp, v4_xy(s.b, coord), none, false, none, none);
}

using PsAluFn = ValueId (*)(PsState &, const PsInst &) noexcept;

ValueId ps_mov(PsState &s, const PsInst &in) noexcept { return ps_read_src(s, in.src[0]); }
template <Op K>
ValueId ps_bin(PsState &s, const PsInst &in) noexcept {
    return s.b.binop(K, ps_read_src(s, in.src[0]), ps_read_src(s, in.src[1]));
}
ValueId ps_mad(PsState &s, const PsInst &in) noexcept {
    ValueId p = s.b.binop(Op::FMul, ps_read_src(s, in.src[0]), ps_read_src(s, in.src[1]));
    return s.b.binop(Op::FAdd, p, ps_read_src(s, in.src[2]));
}
template <uint32_t N>
ValueId ps_dot(PsState &s, const PsInst &in) noexcept {
    return splat_scalar(s.m, s.b, emit_fdot(s.m, s.b, ps_read_src(s, in.src[0]),
                                            ps_read_src(s, in.src[1]), N), 4u);
}
ValueId ps_lrp(PsState &s, const PsInst &in) noexcept {
    return mix_v4(s.m, s.b, ps_read_src(s, in.src[2]), ps_read_src(s, in.src[1]),
                  ps_read_src(s, in.src[0]));
}
template <FCmpPred P, int ThreshHalf>
ValueId ps_sel(PsState &s, const PsInst &in) noexcept {
    ValueId a = ps_read_src(s, in.src[0]), t = ps_read_src(s, in.src[1]), f = ps_read_src(s, in.src[2]);
    ValueId thr = s.m.c_float(ThreshHalf ? 0.5f : 0.0f);
    ValueId out = s.m.c_undef(s.m.ty_f4());
    for (uint32_t c = 0u; c < 4u; ++c) {
        ValueId cond = s.b.fcmp(P, s.b.extract_elt(a, c), thr);
        out = s.b.insert_elt(out, s.b.select(cond, s.b.extract_elt(t, c), s.b.extract_elt(f, c)), c);
    }
    return out;
}
ValueId ps_bem(PsState &s, const PsInst &in) noexcept {
    uint32_t st = (in.dst & 0x7FFu) % kMaxStages;
    int32_t off = static_cast<int32_t>(offsetof(FfpFsUniforms, bump_mat) + st * 16u);
    ValueId bm = emit_buf_load(s.m, s.b, s.fs_u, 2u, s.m.c_i32(off), s.m.ty_f4(), 16u);
    ValueId a = ps_read_src(s, in.src[0]), d = ps_read_src(s, in.src[1]);
    ValueId du = s.b.extract_elt(d, 0u), dv = s.b.extract_elt(d, 1u);
    ValueId u = s.b.binop(Op::FAdd, s.b.extract_elt(a, 0u),
                          s.b.binop(Op::FAdd, s.b.binop(Op::FMul, s.b.extract_elt(bm, 0u), du),
                                    s.b.binop(Op::FMul, s.b.extract_elt(bm, 2u), dv)));
    ValueId v = s.b.binop(Op::FAdd, s.b.extract_elt(a, 1u),
                          s.b.binop(Op::FAdd, s.b.binop(Op::FMul, s.b.extract_elt(bm, 1u), du),
                                    s.b.binop(Op::FMul, s.b.extract_elt(bm, 3u), dv)));
    return s.b.make_f4(u, v, s.b.extract_elt(a, 2u), s.b.extract_elt(a, 3u));
}

struct PsAluEntry {
    uint16_t op;
    uint8_t  has_dst, num_src;
    PsAluFn  fn;
};

constexpr std::array<PsAluEntry, 12> kPsAluOps = {{
    {0u, 0u, 0u, nullptr}, {1u, 1u, 1u, &ps_mov}, {2u, 1u, 2u, &ps_bin<Op::FAdd>},
    {3u, 1u, 2u, &ps_bin<Op::FSub>}, {4u, 1u, 3u, &ps_mad}, {5u, 1u, 2u, &ps_bin<Op::FMul>},
    {8u, 1u, 2u, &ps_dot<3u>}, {9u, 1u, 2u, &ps_dot<4u>}, {18u, 1u, 3u, &ps_lrp},
    {80u, 1u, 3u, &ps_sel<FCmpPred::OGt, 1>}, {88u, 1u, 3u, &ps_sel<FCmpPred::OGe, 0>},
    {89u, 1u, 2u, &ps_bem},
}};

const PsAluEntry *find_ps_alu(uint32_t op) noexcept {
    for (const auto &e : kPsAluOps) {
        if (e.op == op) return &e;
    }
    return nullptr;
}

bool ps_scan_uses_depth(const uint32_t *func, uint32_t dwords, uint32_t minor) noexcept {
    uint32_t i = 1u;
    while (i < dwords) {
        uint32_t op = func[i] & 0xFFFFu;
        if (op == 0xFFFFu) return false;
        if (op == 0xFFFEu) {
            i += 1u + ((func[i] >> 16u) & 0x7FFFu);
            continue;
        }
        if (op == 0xFFFDu) {
            ++i;
            continue;
        }
        if (op == 81u) {
            i += 6u;
            continue;
        }
        if (op == 84u || op == 87u) return true;
        uint8_t hd = 0u, ns = 0u;
        if (const PsAluEntry *a = find_ps_alu(op)) {
            hd = a->has_dst;
            ns = a->num_src;
        } else if (!ps_tex_op_arity(op, minor, hd, ns)) {
            return false;
        }
        i += 1u + hd + ns;
    }
    return false;
}

bool peek_coissue(const uint32_t *func, uint32_t dwords, uint32_t n) noexcept {
    while (n < dwords && (func[n] & 0xFFFFu) == 0xFFFEu) {
        n += 1u + ((func[n] >> 16u) & 0x7FFFu);
    }
    return n < dwords && (func[n] & 0x40000000u) != 0u;
}

bool handle_ps_def(PsState &s, const uint32_t *func, uint32_t dwords, uint32_t &i) noexcept {
    if (i + 6u > dwords) return false;
    uint32_t reg = func[i + 1u] & 0x7FFu;
    if (reg >= 8u) return false;
    s.c_def[reg] = s.m.c_f4(__builtin_bit_cast(float, func[i + 2u]),
                            __builtin_bit_cast(float, func[i + 3u]),
                            __builtin_bit_cast(float, func[i + 4u]),
                            __builtin_bit_cast(float, func[i + 5u]));
    s.has_def[reg] = true;
    i += 6u;
    return true;
}

bool run_ps_stream(PsState &s, const uint32_t *func, uint32_t dwords, const FfpKey &tail) noexcept {
    uint32_t i = 1u;
    while (i < dwords) {
        uint32_t tok = func[i];
        uint32_t op = tok & 0xFFFFu;
        if (op == 0xFFFFu) {
            ps_flush_pending(s);
            return true;
        }
        if (op == 0xFFFEu) {
            i += 1u + ((tok >> 16u) & 0x7FFFu);
            continue;
        }
        if (op == 0xFFFDu) {
            if (s.ver_minor < 4u || s.in_phase2) return false;
            ps_flush_pending(s);
            s.in_phase2 = true;
            ++i;
            continue;
        }
        if (op == 81u) {
            if (!handle_ps_def(s, func, dwords, i)) return false;
            continue;
        }
        uint8_t hd = 0u, ns = 0u;
        const PsAluEntry *alu = find_ps_alu(op);
        if (alu) {
            hd = alu->has_dst;
            ns = alu->num_src;
        } else if (!ps_tex_op_arity(op, s.ver_minor, hd, ns)) {
            return false;
        }
        uint32_t next_i = i + 1u + hd + ns;
        if (next_i > dwords) return false;
        PsInst in{op, hd ? func[i + 1u] : 0u, {0u, 0u, 0u}, (tok & 0x40000000u) != 0u};
        for (uint32_t k = 0u; k < ns; ++k) in.src[k] = func[i + 1u + hd + k];
        if (!in.coissue) ps_flush_pending(s);
        if (alu) {
            if (alu->fn) {
                ValueId res = alu->fn(s, in);
                if (in.coissue) ps_flush_pending(s);
                ps_write_dst(s, in.dst, res, !in.coissue && peek_coissue(func, dwords, next_i));
            }
        } else if (!ps_try_tex_op(s, in, tail)) {
            return false;
        }
        i = next_i;
    }
    return false;
}

bool build_ps1x_mod(const uint32_t *func, uint32_t dwords, const FfpKey &tail, Module &fs_mod) noexcept {
    if (!func || dwords < 2u || (func[0] & 0xFFFFFF00u) != 0xFFFF0100u) return false;
    uint32_t minor = func[0] & 0xFFu;
    if (minor < 1u || minor > 4u) return false;
    bool writes_depth = ps_scan_uses_depth(func, dwords, minor);
    Interp ci = tail.flat_shade ? Interp::Flat : Interp::Perspective;
    static constexpr const char *kTcSem[6] = {
        "user(locn3)", "user(locn4)", "user(locn5)", "user(locn6)", "user(locn7)", "user(locn8)",
    };
    bs_mem::Vec<TypeId> ptys;
    bs_mem::Vec<ParamMeta> pmeta;
    bs_mem::Vec<OutputMeta> ometa;
    ptys.push_back(fs_mod.ty_ptr(fs_mod.ty_i8(), 2u));
    pmeta.push_back(pm_argbuf(kDrawArgBufSlot));
    ptys.push_back(fs_mod.ty_f4());
    pmeta.push_back(pm_frag_in("user(locn0)", "float4", "v0", ci));
    ptys.push_back(fs_mod.ty_f4());
    pmeta.push_back(pm_frag_in("user(locn1)", "float4", "v1", ci));
    ptys.push_back(fs_mod.ty_float());
    pmeta.push_back(pm_frag_in("user(locn2)", "float", "fog"));
    for (uint32_t k = 0u; k < 6u; ++k) {
        ptys.push_back(fs_mod.ty_f4());
        pmeta.push_back(pm_frag_in(kTcSem[k], "float4", "tc"));
    }
    ometa.push_back(om_rt(0u));
    TypeId ret_ty = fs_mod.ty_f4();
    if (writes_depth) {
        ret_ty = fs_mod.ty_struct({fs_mod.ty_f4(), fs_mod.ty_float()}, false);
        ometa.push_back(om_depth());
    }
    FuncId fn = fs_mod.add_entry("d3d8_ps1x_main", Stage::Fragment, ret_ty, ptys, pmeta, ometa);
    Builder b(fs_mod, fn);
    ValueId ab = b.param(0u);
    ValueId z = fs_mod.c_float(0.0f);
    ValueId z4 = fs_mod.c_f4(0.0f, 0.0f, 0.0f, 0.0f);
    PsState s{fs_mod, b, ab, ab_load_buf(fs_mod, b, ab, kAbFsUniforms, 2u),
              ab_load_buf(fs_mod, b, ab, kAbFsConsts, 2u), minor, false, writes_depth, false,
              {z4, z4, z4, z4, z4, z4}, {b.param(4u), b.param(5u), b.param(6u),
              b.param(7u), b.param(8u), b.param(9u)}, {b.param(1u), b.param(2u)},
              {z4, z4, z4, z4, z4, z4, z4, z4}, {}, {z, z, z}, 0u, z, z4, 0u};
    if (!run_ps_stream(s, func, dwords, tail)) return false;
    ValueId col = emit_fs_tail(fs_mod, b, s.fs_u, s.r[0], b.param(3u), tail);
    if (!writes_depth) {
        b.ret(col);
        return true;
    }
    b.ret(b.insert_val(b.insert_val(fs_mod.c_undef(ret_ty), col, 0u), s.depth_out, 1u));
    return true;
}

} // namespace d3d8::kit
