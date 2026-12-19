/*
 * d3d8.patron/kit_d3d8/src/p_d3d8_kit_util.cpp
 * Neutral Smelter Module Builders for D3D8 Utility Passes:
 *   - PRESENT (4):       fullscreen triangle + RGB sample (alpha=1)
 *   - PRESENT_GAMMA (5): fullscreen triangle + 256-entry ushort4 gamma LUT
 *   - CURSOR (6):        unclipped cursor rect + alpha-tested texel read
 *   - PALETTE (7):       P8/A8P8 uint index read + 256-entry RGBA8 palette expansion
 *   - BLIT (8):          fullscreen triangle + RGBA sample
 */
#include "p_d3d8_kit_internal.hpp"

namespace p_d3d8_kit {

namespace {

constexpr uint32_t kKindPresent      = 4u;
constexpr uint32_t kKindPresentGamma = 5u;
constexpr uint32_t kKindCursor       = 6u;
constexpr uint32_t kKindPalette      = 7u;
constexpr uint32_t kKindBlit         = 8u;

/* Fullscreen triangle matching engine_present_vs:
 *   t = float2(float((vid << 1) & 2), float(vid & 2))
 *   pos = float4(t.x * 2 - 1, 1 - t.y * 2, 0, 1)
 *   uv  = uv_rect.xy + (uv_rect.zw - uv_rect.xy) * t */
void emit_present_vs(Module &mod, const char *entry_name, bool with_uv) {
    TypeId i8p_con = mod.ty_ptr(mod.ty_i8(), 2u);
    if (!with_uv) {
        FuncId vs = mod.add_entry(entry_name, Stage::Vertex, mod.ty_f4(),
                                  {mod.ty_i32()}, {pm_vid()}, {om_pos()});
        Builder b(mod, vs);
        ValueId vid = b.param(0u);
        ValueId tx  = b.cast(Op::UIToFP, b.binop(Op::And, b.binop(Op::Shl, vid, mod.c_i32(1)), mod.c_i32(2)), mod.ty_float());
        ValueId ty  = b.cast(Op::UIToFP, b.binop(Op::And, vid, mod.c_i32(2)), mod.ty_float());
        ValueId px  = b.binop(Op::FSub, b.binop(Op::FMul, tx, mod.c_float(2.0f)), mod.c_float(1.0f));
        ValueId py  = b.binop(Op::FSub, mod.c_float(1.0f), b.binop(Op::FMul, ty, mod.c_float(2.0f)));
        b.ret(b.make_f4(px, py, mod.c_float(0.0f), mod.c_float(1.0f)));
        return;
    }

    TypeId ret_ty = mod.ty_struct({mod.ty_f4(), mod.ty_f2()}, false);
    FuncId vs = mod.add_entry(
        entry_name, Stage::Vertex, ret_ty,
        {mod.ty_i32(), i8p_con},
        {pm_vid(), pm_buf(0u, 2u, false, 16u, 16u, "float4", "uv_rect")},
        {om_pos(), om_vout("user(locn0)", "float2", "uv")});
    Builder b(mod, vs);
    ValueId vid  = b.param(0u);
    ValueId uvp  = b.param(1u);
    ValueId rect = emit_buf_load(mod, b, uvp, 2u, mod.c_i32(0), mod.ty_f4(), 16u);
    ValueId tx   = b.cast(Op::UIToFP, b.binop(Op::And, b.binop(Op::Shl, vid, mod.c_i32(1)), mod.c_i32(2)), mod.ty_float());
    ValueId ty   = b.cast(Op::UIToFP, b.binop(Op::And, vid, mod.c_i32(2)), mod.ty_float());
    ValueId px   = b.binop(Op::FSub, b.binop(Op::FMul, tx, mod.c_float(2.0f)), mod.c_float(1.0f));
    ValueId py   = b.binop(Op::FSub, mod.c_float(1.0f), b.binop(Op::FMul, ty, mod.c_float(2.0f)));
    ValueId pos  = b.make_f4(px, py, mod.c_float(0.0f), mod.c_float(1.0f));

    ValueId u0 = b.extract_elt(rect, 0u);
    ValueId v0 = b.extract_elt(rect, 1u);
    ValueId u1 = b.extract_elt(rect, 2u);
    ValueId v1 = b.extract_elt(rect, 3u);
    ValueId u  = b.binop(Op::FAdd, u0, b.binop(Op::FMul, b.binop(Op::FSub, u1, u0), tx));
    ValueId v  = b.binop(Op::FAdd, v0, b.binop(Op::FMul, b.binop(Op::FSub, v1, v0), ty));
    ValueId uv = b.make_f2(u, v);

    ValueId out = b.insert_val(mod.c_undef(ret_ty), pos, 0u);
    out = b.insert_val(out, uv, 1u);
    b.ret(out);
}

void emit_present_or_blit_fs(Module &mod, const char *entry_name, bool force_opaque) {
    FuncId fs = mod.add_entry(
        entry_name, Stage::Fragment, mod.ty_f4(),
        {mod.ty_f2(), mod.ty_tex2d_ptr(), mod.ty_sampler_ptr()},
        {pm_frag_in("user(locn0)", "float2", "uv"),
         pm_tex2d(0u, 0u, "texture2d<float>", "source"),
         pm_smp(0u, "smp")},
        {om_rt(0u)});
    Builder b(mod, fs);
    ValueId uv  = b.param(0u);
    ValueId tex = b.param(1u);
    ValueId smp = b.param(2u);
    ValueId c   = b.sample_2d_ext(tex, smp, uv, mod.c_zero(mod.ty_i2()), false,
                                  mod.c_float(0.0f), mod.c_float(0.0f));
    if (force_opaque) {
        c = b.insert_elt(c, mod.c_float(1.0f), 3u);
    }
    b.ret(c);
}

void emit_present_gamma_fs(Module &mod) {
    TypeId i8p_con = mod.ty_ptr(mod.ty_i8(), 2u);
    FuncId fs = mod.add_entry(
        "engine_present_gamma_fs", Stage::Fragment, mod.ty_f4(),
        {mod.ty_f2(), mod.ty_tex2d_ptr(), mod.ty_sampler_ptr(), i8p_con},
        {pm_frag_in("user(locn0)", "float2", "uv"),
         pm_tex2d(0u, 0u, "texture2d<float>", "source"),
         pm_smp(0u, "smp"),
         pm_buf(P_D3D8_SLOT_FS_UTIL, 2u, false, 8u, 8u, "ushort4", "ramp")},
        {om_rt(0u)});
    Builder b(mod, fs);
    ValueId uv   = b.param(0u);
    ValueId tex  = b.param(1u);
    ValueId smp  = b.param(2u);
    ValueId ramp = b.param(3u);

    ValueId c   = b.sample_2d_ext(tex, smp, uv, mod.c_zero(mod.ty_i2()), false,
                                  mod.c_float(0.0f), mod.c_float(0.0f));
    ValueId inv = mod.c_float(1.0f / 65535.0f);
    ValueId ch[3];
    for (uint32_t k = 0u; k < 3u; k++) {
        ValueId s   = sat_s(mod, b, b.extract_elt(c, k));
        ValueId rf  = b.air_unary("air.rint.f32", b.binop(Op::FMul, s, mod.c_float(255.0f)), false);
        ValueId idx = b.binop(Op::And, b.cast(Op::FPToUI, rf, mod.ty_i32()), mod.c_i32(255));
        ValueId off = b.binop(Op::Add, b.binop(Op::Shl, idx, mod.c_i32(3)), mod.c_i32((int32_t)(k * 2u)));
        ValueId u16 = emit_buf_load(mod, b, ramp, 2u, off, mod.ty_i16(), 2u);
        ValueId u32 = b.cast(Op::ZExt, u16, mod.ty_i32());
        ch[k]       = b.binop(Op::FMul, b.cast(Op::UIToFP, u32, mod.ty_float()), inv);
    }
    b.ret(b.make_f4(ch[0], ch[1], ch[2], mod.c_float(1.0f)));
}

void emit_cursor_fs(Module &mod) {
    TypeId i8p_con = mod.ty_ptr(mod.ty_i8(), 2u);
    FuncId fs = mod.add_entry(
        "engine_cursor_fs", Stage::Fragment, mod.ty_f4(),
        {mod.ty_f4(), mod.ty_tex2d_ptr(), i8p_con},
        {pm_frag_pos(),
         pm_tex2d(0u, 1u, "texture2d<float, read>", "image"),
         pm_buf(P_D3D8_SLOT_FS_UTIL, 2u, false, 16u, 16u, "float4", "place")},
        {om_rt(0u)});
    Builder b(mod, fs);
    ValueId pos   = b.param(0u);
    ValueId image = b.param(1u);
    ValueId place = b.param(2u);

    ValueId pl   = emit_buf_load(mod, b, place, 2u, mod.c_i32(0), mod.ty_f4(), 16u);
    ValueId w_i  = b.tex_query_i32("air.get_width_texture_2d", image, mod.c_i32(0));
    ValueId h_i  = b.tex_query_i32("air.get_height_texture_2d", image, mod.c_i32(0));
    ValueId wm1  = b.select(b.icmp(ICmpPred::UGt, w_i, mod.c_i32(0)), b.binop(Op::Sub, w_i, mod.c_i32(1)), mod.c_i32(0));
    ValueId hm1  = b.select(b.icmp(ICmpPred::UGt, h_i, mod.c_i32(0)), b.binop(Op::Sub, h_i, mod.c_i32(1)), mod.c_i32(0));

    ValueId fx = b.air_unary("air.floor.f32",
                             b.binop(Op::FMul, b.binop(Op::FSub, b.extract_elt(pos, 0u), b.extract_elt(pl, 0u)),
                                     b.extract_elt(pl, 2u)), false);
    ValueId fy = b.air_unary("air.floor.f32",
                             b.binop(Op::FMul, b.binop(Op::FSub, b.extract_elt(pos, 1u), b.extract_elt(pl, 1u)),
                                     b.extract_elt(pl, 3u)), false);
    ValueId ix = b.cast(Op::FPToUI, fmax_s(b, fx, mod.c_float(0.0f)), mod.ty_i32());
    ValueId iy = b.cast(Op::FPToUI, fmax_s(b, fy, mod.c_float(0.0f)), mod.ty_i32());
    ix = b.select(b.icmp(ICmpPred::ULt, ix, wm1), ix, wm1);
    iy = b.select(b.icmp(ICmpPred::ULt, iy, hm1), iy, hm1);

    ValueId c = b.read_tex_generic(1u, false, false, 0u, 1u, image, make_i2(mod, b, ix, iy),
                                   mod.c_i32(0), mod.c_i32(0), mod.c_i32(0));

    BlockId kill_bb = b.new_block();
    BlockId keep_bb = b.new_block();
    b.cond_br(b.fcmp(FCmpPred::OLt, b.extract_elt(c, 3u), mod.c_float(0.5f)), kill_bb, keep_bb);

    b.set_block(kill_bb);
    b.discard_fragment();
    b.ret(mod.c_zero(mod.ty_f4()));

    b.set_block(keep_bb);
    b.ret(b.insert_elt(c, mod.c_float(1.0f), 3u));
}

void emit_palette_fs(Module &mod) {
    TypeId i8p_con = mod.ty_ptr(mod.ty_i8(), 2u);
    FuncId fs = mod.add_entry(
        "engine_palette_fs", Stage::Fragment, mod.ty_f4(),
        {mod.ty_f4(), mod.ty_tex2d_ptr(), i8p_con},
        {pm_frag_pos(),
         pm_tex2d(0u, 1u, "texture2d<uint, read>", "indices"),
         pm_buf(P_D3D8_SLOT_FS_UTIL, 2u, false, 16u, 16u, "PaletteExpand", "u")},
        {om_rt(0u)});
    Builder b(mod, fs);
    ValueId pos     = b.param(0u);
    ValueId indices = b.param(1u);
    ValueId u_ptr   = b.param(2u);

    ValueId level   = emit_buf_load(mod, b, u_ptr, 2u, mod.c_i32(0), mod.ty_i32(), 4u);
    ValueId amode   = emit_buf_load(mod, b, u_ptr, 2u, mod.c_i32(4), mod.ty_i32(), 4u);
    ValueId ix      = b.cast(Op::FPToUI, fmax_s(b, b.extract_elt(pos, 0u), mod.c_float(0.0f)), mod.ty_i32());
    ValueId iy      = b.cast(Op::FPToUI, fmax_s(b, b.extract_elt(pos, 1u), mod.c_float(0.0f)), mod.ty_i32());
    ValueId t       = b.read_tex_generic(1u, false, false, 1u, 1u, indices, make_i2(mod, b, ix, iy),
                                         mod.c_i32(0), mod.c_i32(0), level);

    ValueId pidx    = b.binop(Op::And, b.extract_elt(t, 0u), mod.c_i32(255));
    ValueId poff    = b.binop(Op::Add, mod.c_i32(16), b.binop(Op::Shl, pidx, mod.c_i32(2)));
    ValueId packed  = emit_buf_load(mod, b, u_ptr, 2u, poff, mod.ty_i32(), 4u);

    ValueId inv255  = mod.c_float(1.0f / 255.0f);
    ValueId r = b.binop(Op::FMul, b.cast(Op::UIToFP, b.binop(Op::And, packed, mod.c_i32(255)), mod.ty_float()), inv255);
    ValueId g = b.binop(Op::FMul, b.cast(Op::UIToFP, b.binop(Op::And, b.binop(Op::LShr, packed, mod.c_i32(8)), mod.c_i32(255)), mod.ty_float()), inv255);
    ValueId bl = b.binop(Op::FMul, b.cast(Op::UIToFP, b.binop(Op::And, b.binop(Op::LShr, packed, mod.c_i32(16)), mod.c_i32(255)), mod.ty_float()), inv255);
    ValueId ea = b.binop(Op::FMul, b.cast(Op::UIToFP, b.binop(Op::LShr, packed, mod.c_i32(24)), mod.ty_float()), inv255);
    ValueId ta = b.binop(Op::FMul, b.cast(Op::UIToFP, b.extract_elt(t, 1u), mod.ty_float()), inv255);

    ValueId a_non1 = b.select(b.icmp(ICmpPred::Eq, amode, mod.c_i32(2)), ta, mod.c_float(1.0f));
    ValueId alpha  = b.select(b.icmp(ICmpPred::Eq, amode, mod.c_i32(1)), ea, a_non1);
    b.ret(b.make_f4(r, g, bl, alpha));
}

}  // namespace

bool build_util_pair(uint32_t pipe_kind, Module &vs_mod, Module &fs_mod) {
    switch (pipe_kind) {
        case kKindPresent:
            emit_present_vs(vs_mod, "engine_present_vs", true);
            emit_present_or_blit_fs(fs_mod, "engine_present_fs", true);
            return true;
        case kKindPresentGamma:
            emit_present_vs(vs_mod, "engine_present_vs", true);
            emit_present_gamma_fs(fs_mod);
            return true;
        case kKindCursor:
            emit_present_vs(vs_mod, "engine_cursor_vs", false);
            emit_cursor_fs(fs_mod);
            return true;
        case kKindPalette:
            emit_present_vs(vs_mod, "engine_present_vs", true);
            emit_palette_fs(fs_mod);
            return true;
        case kKindBlit:
            emit_present_vs(vs_mod, "engine_present_vs", true);
            emit_present_or_blit_fs(fs_mod, "engine_blit_fs", false);
            return true;
        default:
            return false;
    }
}

}  // namespace p_d3d8_kit
