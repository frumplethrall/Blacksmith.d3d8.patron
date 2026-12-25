/*
 * d3d8.patron/kit_d3d8/p_d3d8_kit_util.cpp
 * Table-driven Smelter AIR builders for the 5 D3D8 utility shader pairs:
 * Present, PresentGamma, Cursor, PaletteExpand, and Blit.
 */
#include "p_d3d8_kit_mir.hpp"
#include <array>

namespace d3d8::kit {
namespace {

void emit_tri_vs(Module &m, const char *name, bool with_uv) noexcept {
    TypeId i8p = m.ty_ptr(m.ty_i8(), 2u);
    if (!with_uv) {
        FuncId fn = m.add_entry(name, Stage::Vertex, m.ty_f4(), {m.ty_i32()},
                                {pm_vid()}, {om_pos()});
        Builder b(m, fn);
        ValueId vid = b.param(0u);
        ValueId tx = b.cast(Op::UIToFP, b.binop(Op::And, b.binop(Op::Shl, vid, m.c_i32(1)), m.c_i32(2)), m.ty_float());
        ValueId ty = b.cast(Op::UIToFP, b.binop(Op::And, vid, m.c_i32(2)), m.ty_float());
        ValueId px = b.binop(Op::FSub, b.binop(Op::FMul, tx, m.c_float(2.0f)), m.c_float(1.0f));
        ValueId py = b.binop(Op::FSub, m.c_float(1.0f), b.binop(Op::FMul, ty, m.c_float(2.0f)));
        b.ret(b.make_f4(px, py, m.c_float(0.0f), m.c_float(1.0f)));
        return;
    }
    TypeId rt = m.ty_struct({m.ty_f4(), m.ty_f2()}, false);
    FuncId fn = m.add_entry(name, Stage::Vertex, rt, {m.ty_i32(), i8p},
                            {pm_vid(), pm_buf(0u, 2u, 16u, "float4", "uv_rect")},
                            {om_pos(), om_vout("user(locn0)", "float2", "uv")});
    Builder b(m, fn);
    ValueId vid = b.param(0u);
    ValueId rect = emit_buf_load(m, b, b.param(1u), 2u, m.c_i32(0), m.ty_f4(), 16u);
    ValueId tx = b.cast(Op::UIToFP, b.binop(Op::And, b.binop(Op::Shl, vid, m.c_i32(1)), m.c_i32(2)), m.ty_float());
    ValueId ty = b.cast(Op::UIToFP, b.binop(Op::And, vid, m.c_i32(2)), m.ty_float());
    ValueId pos = b.make_f4(b.binop(Op::FSub, b.binop(Op::FMul, tx, m.c_float(2.0f)), m.c_float(1.0f)),
                            b.binop(Op::FSub, m.c_float(1.0f), b.binop(Op::FMul, ty, m.c_float(2.0f))),
                            m.c_float(0.0f), m.c_float(1.0f));
    ValueId u0 = b.extract_elt(rect, 0u), v0 = b.extract_elt(rect, 1u);
    ValueId u1 = b.extract_elt(rect, 2u), v1 = b.extract_elt(rect, 3u);
    ValueId uv = b.make_f2(b.binop(Op::FAdd, u0, b.binop(Op::FMul, b.binop(Op::FSub, u1, u0), tx)),
                           b.binop(Op::FAdd, v0, b.binop(Op::FMul, b.binop(Op::FSub, v1, v0), ty)));
    b.ret(b.insert_val(b.insert_val(m.c_undef(rt), pos, 0u), uv, 1u));
}

void emit_sample_fs(Module &m, const char *name, bool force_alpha1) noexcept {
    FuncId fn = m.add_entry(
        name, Stage::Fragment, m.ty_f4(),
        {m.ty_f2(), m.ty_tex2d_ptr(), m.ty_sampler_ptr()},
        {pm_frag_in("user(locn0)", "float2", "uv"),
         pm_tex2d(0u, 0u, "texture2d<float, access::sample>", "tex"), pm_smp(0u, "smp")},
        {om_rt(0u)});
    Builder b(m, fn);
    ValueId col = b.sample_2d_lod(b.param(1u), b.param(2u), b.param(0u), m.c_float(0.0f));
    b.ret(force_alpha1 ? b.insert_elt(col, m.c_float(1.0f), 3u) : col);
}

void emit_gamma_fs(Module &m) noexcept {
    TypeId i8p = m.ty_ptr(m.ty_i8(), 2u);
    FuncId fn = m.add_entry(
        "d3d8_present_gamma_fs", Stage::Fragment, m.ty_f4(),
        {m.ty_f2(), m.ty_tex2d_ptr(), m.ty_sampler_ptr(), i8p},
        {pm_frag_in("user(locn0)", "float2", "uv"),
         pm_tex2d(0u, 0u, "texture2d<float, access::sample>", "tex"), pm_smp(0u, "smp"),
         pm_buf(28u, 2u, 8u, "ushort4", "gamma_lut")},
        {om_rt(0u)});
    Builder b(m, fn);
    ValueId col = b.sample_2d_lod(b.param(1u), b.param(2u), b.param(0u), m.c_float(0.0f));
    ValueId lut = b.param(3u);
    auto lut_ch = [&](uint32_t ch) noexcept {
        ValueId sc = b.binop(Op::FMul, sat_s(m, b, b.extract_elt(col, ch)), m.c_float(255.0f));
        ValueId idx = b.cast(Op::FPToUI, b.binop(Op::FAdd, sc, m.c_float(0.5f)), m.ty_i32());
        ValueId off = b.binop(Op::Add, b.binop(Op::Mul, idx, m.c_i32(8)), m.c_i32(static_cast<int32_t>(ch * 2u)));
        ValueId u16 = emit_buf_load(m, b, lut, 2u, off, m.ty_i16(), 2u);
        return b.binop(Op::FMul, b.cast(Op::UIToFP, u16, m.ty_float()), m.c_float(1.0f / 65535.0f));
    };
    b.ret(b.make_f4(lut_ch(0u), lut_ch(1u), lut_ch(2u), m.c_float(1.0f)));
}

void build_present(Module &vs, Module &fs) noexcept {
    emit_tri_vs(vs, "d3d8_present_vs", true);
    emit_sample_fs(fs, "d3d8_present_fs", true);
}
void build_gamma(Module &vs, Module &fs) noexcept {
    emit_tri_vs(vs, "d3d8_present_vs", true);
    emit_gamma_fs(fs);
}
void build_blit(Module &vs, Module &fs) noexcept {
    emit_tri_vs(vs, "d3d8_blit_vs", true);
    emit_sample_fs(fs, "d3d8_blit_fs", false);
}

using UtilBuildFn = void (*)(Module &, Module &) noexcept;
constexpr std::array<UtilBuildFn, kUtilCount> kUtilTable = {
    &build_present, &build_gamma, nullptr, nullptr, &build_blit,
};

} // namespace

bool build_util_pair(UtilShaderKind kind, Module &vs_mod, Module &fs_mod) noexcept {
    uint32_t idx = static_cast<uint32_t>(kind);
    if (idx >= kUtilTable.size() || !kUtilTable[idx]) return false;
    kUtilTable[idx](vs_mod, fs_mod);
    return true;
}

} // namespace d3d8::kit
