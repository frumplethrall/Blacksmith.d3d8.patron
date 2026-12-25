/*
 * d3d8.patron/kit_d3d8/p_d3d8_kit_vdecl.cpp
 * Table-driven DX8 FVF & D3DVSD vertex declaration decoder, pull-vertex AIR
 * emitter, and shared fragment fog / alpha-test tail builder.
 */
#include "p_d3d8_kit_mir.hpp"
#include "bs_bellows_mem_cpp.hpp"
#include <array>

namespace d3d8::kit {
namespace {

constexpr std::array<uint8_t, 8> kVdtBytes = {4u, 8u, 12u, 16u, 4u, 4u, 4u, 8u};
constexpr std::array<uint8_t, 4> kTexFvfType = {1u, 2u, 3u, 0u}; /* 2,3,4,1 floats */

void push_attr(VtxDeclLayout &out, uint8_t reg, uint8_t stream, uint8_t type,
               uint16_t &off) noexcept {
    if (reg < kMaxVtxAttrs && type < kVdtBytes.size()) {
        out.attrs[reg] = {reg, stream, type, 1u, off, 0u};
        ++out.attr_count;
    }
    if (type < kVdtBytes.size()) off = static_cast<uint16_t>(off + kVdtBytes[type]);
}

} // namespace

bool decode_fvf_layout(uint32_t fvf, VtxDeclLayout &out) noexcept {
    bs_mem::zero_obj(out);
    if ((fvf & 1u) != 0u) return false; /* D3DFVF_RESERVED0 must be 0 */
    out.fvf = fvf;
    uint16_t off = 0u;
    uint32_t pos = fvf & 0x000Eu;
    if (pos == 0x0004u) {
        out.is_rhw = true;
        push_attr(out, 0u, 0u, 3u, off); /* FLOAT4 XYZRHW */
    } else if (pos != 0u) {
        push_attr(out, 0u, 0u, 2u, off); /* FLOAT3 XYZ */
        uint32_t betas = (pos >= 0x0006u) ? ((pos - 0x0004u) >> 1) : 0u;
        bool last_u8 = (fvf & 0x1000u) != 0u;
        uint32_t flt_b = (last_u8 && betas > 0u) ? (betas - 1u) : betas;
        if (flt_b > 0u && flt_b <= 4u) {
            out.blend_weights = flt_b;
            push_attr(out, 1u, 0u, static_cast<uint8_t>(flt_b - 1u), off);
        }
        if (last_u8 && betas > 0u) {
            out.indexed_blend = true;
            push_attr(out, 2u, 0u, 5u, off); /* UBYTE4 BLENDINDICES */
        }
    }
    if ((fvf & 0x0010u) != 0u) push_attr(out, 3u, 0u, 2u, off); /* NORMAL */
    if ((fvf & 0x0020u) != 0u) push_attr(out, 4u, 0u, 0u, off); /* PSIZE */
    if ((fvf & 0x0040u) != 0u) push_attr(out, 5u, 0u, 4u, off); /* DIFFUSE */
    if ((fvf & 0x0080u) != 0u) push_attr(out, 6u, 0u, 4u, off); /* SPECULAR */
    uint32_t tcnt = (fvf & 0x0F00u) >> 8;
    if (tcnt > kMaxStages) tcnt = kMaxStages;
    for (uint32_t i = 0u; i < tcnt; ++i) {
        uint8_t tc = kTexFvfType[(fvf >> (16u + i * 2u)) & 3u];
        push_attr(out, static_cast<uint8_t>(7u + i), 0u, tc, off);
    }
    return true;
}

bool decode_vdecl_layout(const uint32_t *tokens, uint32_t dwords, VtxDeclLayout &out) noexcept {
    bs_mem::zero_obj(out);
    if (!tokens || dwords == 0u) return false;
    uint8_t stream = 0u;
    bool stream_ok = true;
    uint16_t off[kMaxStages];
    bs_mem::zero_obj(off);
    for (uint32_t i = 0u; i < dwords; ) {
        uint32_t w = tokens[i++];
        uint32_t kind = (w >> 29) & 7u;
        if (kind == 7u) return true;
        if (kind == 1u) {
            stream_ok = ((w & (1u << 28)) == 0u) && ((w & 0xFu) < kMaxStages);
            if (stream_ok) stream = static_cast<uint8_t>(w & 0xFu);
        } else if (kind == 2u) {
            if (!stream_ok) continue;
            if ((w & (1u << 28)) != 0u) {
                off[stream] = static_cast<uint16_t>(off[stream] + (((w >> 16) & 0xFu) * 4u));
            } else {
                uint8_t reg = static_cast<uint8_t>(w & 0x1Fu);
                uint8_t type = static_cast<uint8_t>((w >> 16) & 0xFu);
                push_attr(out, reg, stream, type, off[stream]);
                if (reg == 0u && type == 3u) out.is_rhw = true;
                if (reg == 1u && type <= 3u) out.blend_weights = static_cast<uint32_t>(type) + 1u;
                if (reg == 2u) out.indexed_blend = true;
            }
        } else if (kind == 4u) {
            uint32_t cnt = (w >> 25) & 0xFu;
            uint32_t addr = w & 0x7Fu;
            if (i + cnt * 4u > dwords) return false;
            for (uint32_t c = 0u; c < cnt; ++c) {
                if (out.const_count < 16u && addr + c < kMaxVsConsts) {
                    VtxConstDef &cd = out.consts[out.const_count++];
                    cd.reg = addr + c;
                    bs_mem_copy(nullptr, cd.val, 16u, &tokens[i + c * 4u], 16u);
                }
            }
            i += cnt * 4u;
        } else if (kind == 5u) {
            i += (w >> 24) & 0x1Fu;
        }
    }
    return false;
}

namespace {

using PullFn = ValueId (*)(Module &, Builder &, ValueId, ValueId) noexcept;

ValueId pull_f1(Module &m, Builder &b, ValueId p, ValueId off) noexcept {
    return b.make_f4(emit_buf_load(m, b, p, 1u, off, m.ty_float(), 4u),
                     m.c_float(0.0f), m.c_float(0.0f), m.c_float(1.0f));
}
ValueId pull_f2(Module &m, Builder &b, ValueId p, ValueId off) noexcept {
    ValueId x = emit_buf_load(m, b, p, 1u, off, m.ty_float(), 4u);
    ValueId y = emit_buf_load(m, b, p, 1u, b.binop(Op::Add, off, m.c_i32(4)), m.ty_float(), 4u);
    return b.make_f4(x, y, m.c_float(0.0f), m.c_float(1.0f));
}
ValueId pull_f3(Module &m, Builder &b, ValueId p, ValueId off) noexcept {
    ValueId x = emit_buf_load(m, b, p, 1u, off, m.ty_float(), 4u);
    ValueId y = emit_buf_load(m, b, p, 1u, b.binop(Op::Add, off, m.c_i32(4)), m.ty_float(), 4u);
    ValueId z = emit_buf_load(m, b, p, 1u, b.binop(Op::Add, off, m.c_i32(8)), m.ty_float(), 4u);
    return b.make_f4(x, y, z, m.c_float(1.0f));
}
ValueId pull_f4(Module &m, Builder &b, ValueId p, ValueId off) noexcept {
    ValueId x = emit_buf_load(m, b, p, 1u, off, m.ty_float(), 4u);
    ValueId y = emit_buf_load(m, b, p, 1u, b.binop(Op::Add, off, m.c_i32(4)), m.ty_float(), 4u);
    ValueId z = emit_buf_load(m, b, p, 1u, b.binop(Op::Add, off, m.c_i32(8)), m.ty_float(), 4u);
    ValueId w = emit_buf_load(m, b, p, 1u, b.binop(Op::Add, off, m.c_i32(12)), m.ty_float(), 4u);
    return b.make_f4(x, y, z, w);
}
ValueId pull_color(Module &m, Builder &b, ValueId p, ValueId off) noexcept {
    return unpack_bgra8(m, b, emit_buf_load(m, b, p, 1u, off, m.ty_i32(), 4u));
}
ValueId pull_u8x4(Module &m, Builder &b, ValueId p, ValueId off) noexcept {
    ValueId u = emit_buf_load(m, b, p, 1u, off, m.ty_i32(), 4u);
    ValueId m8 = m.c_i32(0xFF);
    auto lane = [&](int32_t sh) noexcept {
        ValueId v = sh ? b.binop(Op::LShr, u, m.c_i32(sh)) : u;
        return b.cast(Op::UIToFP, b.binop(Op::And, v, m8), m.ty_float());
    };
    return b.make_f4(lane(0), lane(8), lane(16), lane(24));
}
ValueId pull_s16x2(Module &m, Builder &b, ValueId p, ValueId off) noexcept {
    ValueId o2 = b.binop(Op::Add, off, m.c_i32(2));
    ValueId s0 = b.cast(Op::SIToFP, emit_buf_load(m, b, p, 1u, off, m.ty_i16(), 2u), m.ty_float());
    ValueId s1 = b.cast(Op::SIToFP, emit_buf_load(m, b, p, 1u, o2, m.ty_i16(), 2u), m.ty_float());
    return b.make_f4(s0, s1, m.c_float(0.0f), m.c_float(1.0f));
}
ValueId pull_s16x4(Module &m, Builder &b, ValueId p, ValueId off) noexcept {
    auto ld = [&](int32_t d) noexcept {
        ValueId a = d ? b.binop(Op::Add, off, m.c_i32(d)) : off;
        return b.cast(Op::SIToFP, emit_buf_load(m, b, p, 1u, a, m.ty_i16(), 2u), m.ty_float());
    };
    return b.make_f4(ld(0), ld(2), ld(4), ld(6));
}

constexpr std::array<PullFn, 8> kPullTable = {
    &pull_f1, &pull_f2, &pull_f3, &pull_f4, &pull_color, &pull_u8x4, &pull_s16x2, &pull_s16x4,
};

constexpr std::array<FCmpPred, 9> kAlphaPred = {
    FCmpPred::OEq, FCmpPred::OEq, FCmpPred::OLt, FCmpPred::OEq, FCmpPred::OLe,
    FCmpPred::OGt, FCmpPred::ONe, FCmpPred::OGe, FCmpPred::OEq,
};

} // namespace

ValueId emit_pull_vtx_attr(Module &m, Builder &b, ValueId ab, ValueId vs_u,
                           ValueId vid, const VtxAttr &attr) noexcept {
    if (!attr.present || attr.stream >= kMaxStages || attr.type >= kPullTable.size()) {
        return m.c_f4(0.0f, 0.0f, 0.0f, 1.0f);
    }
    ValueId sptr = ab_load_buf(m, b, ab, kAbVtxStreamBase + attr.stream, 1u);
    int32_t st_off = static_cast<int32_t>(offsetof(FfpVsUniforms, stream_strides) + attr.stream * 4u);
    ValueId stride = emit_buf_load(m, b, vs_u, 2u, m.c_i32(st_off), m.ty_i32(), 4u);
    ValueId base = b.binop(Op::Add, b.binop(Op::Mul, vid, stride), m.c_i32(attr.offset));
    return kPullTable[attr.type](m, b, sptr, base);
}

ValueId emit_fs_tail(Module &m, Builder &b, ValueId fs_u, ValueId col,
                     ValueId fog_v, const FfpKey &key) noexcept {
    if (key.alpha_test_en && key.alpha_func >= 1u && key.alpha_func <= 7u) {
        if (key.alpha_func == 1u) {
            b.discard_fragment();
        } else {
            ValueId ref = emit_buf_load(m, b, fs_u, 2u, m.c_i32(44), m.ty_float(), 4u);
            ValueId pass = b.fcmp(kAlphaPred[key.alpha_func], b.extract_elt(col, 3u), ref);
            BlockId disc_bb = b.new_block();
            BlockId cont_bb = b.new_block();
            b.cond_br(pass, cont_bb, disc_bb);
            b.set_block(disc_bb);
            b.discard_fragment();
            b.br(cont_bb);
            b.set_block(cont_bb);
        }
    }
    if (key.fog_en) {
        ValueId fcol = emit_buf_load(m, b, fs_u, 2u, m.c_i32(16), m.ty_f4(), 16u);
        ValueId ft = splat_scalar(m, b, sat_s(m, b, fog_v), 4u);
        ValueId blended = mix_v4(m, b, fcol, col, ft);
        col = b.insert_elt(blended, b.extract_elt(col, 3u), 3u);
    }
    return col;
}

} // namespace d3d8::kit
