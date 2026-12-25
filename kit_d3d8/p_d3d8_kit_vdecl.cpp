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
    uint16_t off = 0u;
    for (uint32_t i = 0u; i < dwords; ) {
        uint32_t w = tokens[i++];
        uint32_t kind = (w >> 29) & 7u;
        if (kind == 7u) return true;
        if (kind == 1u) {
            stream = static_cast<uint8_t>(w & 0xFu);
            off = 0u;
        } else if (kind == 2u) {
            if ((w & (1u << 28)) != 0u) {
                off = static_cast<uint16_t>(off + (((w >> 16) & 0xFu) * 4u));
            } else {
                push_attr(out, static_cast<uint8_t>(w & 0x1Fu), stream,
                          static_cast<uint8_t>((w >> 16) & 0xFu), off);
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

} // namespace d3d8::kit
