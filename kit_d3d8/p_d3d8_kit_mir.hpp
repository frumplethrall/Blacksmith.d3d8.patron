/*
 * d3d8.patron/kit_d3d8/p_d3d8_kit_mir.hpp
 * Internal C++20 neutral bs::mir builder helpers shared across kit_d3d8 modules.
 */
#ifndef P_D3D8_KIT_MIR_HPP
#define P_D3D8_KIT_MIR_HPP

#include "bs_smelter_ops_cpp.hpp"
#include "p_d3d8_kit.hpp"
#include <cstdint>

namespace d3d8::kit {

using bs::mir::BlockId;
using bs::mir::Builder;
using bs::mir::FCmpPred;
using bs::mir::FuncId;
using bs::mir::ICmpPred;
using bs::mir::Interp;
using bs::mir::Module;
using bs::mir::Op;
using bs::mir::OutputKind;
using bs::mir::OutputMeta;
using bs::mir::ParamKind;
using bs::mir::ParamMeta;
using bs::mir::Stage;
using bs::mir::TypeId;
using bs::mir::ValueId;
using forge_air::emit_buf_load;
using forge_air::emit_fdot;
using forge_air::emit_fneg;
using forge_air::splat_scalar;

inline ParamMeta pm_vid() noexcept {
    ParamMeta pm;
    pm.kind = ParamKind::VertexId;
    pm.type_name = "uint";
    pm.arg_name = "vid";
    return pm;
}

inline ParamMeta pm_frag_pos() noexcept {
    ParamMeta pm;
    pm.kind = ParamKind::Position;
    pm.type_name = "float4";
    pm.arg_name = "pos";
    return pm;
}

inline ParamMeta pm_point_coord() noexcept {
    ParamMeta pm;
    pm.kind = ParamKind::PointCoord;
    pm.type_name = "float2";
    pm.arg_name = "pcoord";
    return pm;
}

inline ParamMeta pm_buf(uint32_t loc, uint32_t as, uint32_t esz,
                        const char *tname, const char *aname) noexcept {
    ParamMeta pm;
    pm.kind = ParamKind::Buffer;
    pm.location = loc;
    pm.addrspace = as;
    pm.elem_size = esz;
    pm.elem_align = esz;
    pm.type_name = tname;
    pm.arg_name = aname;
    return pm;
}

inline ParamMeta pm_argbuf(uint32_t loc) noexcept {
    return pm_buf(loc, 2u, 8u, "ulong", "d3d8_ab");
}

inline ParamMeta pm_tex2d(uint32_t loc, uint8_t access,
                          const char *tname, const char *aname) noexcept {
    ParamMeta pm;
    pm.kind = ParamKind::Texture2D;
    pm.location = loc;
    pm.tex_access = access;
    pm.type_name = tname;
    pm.arg_name = aname;
    return pm;
}

inline ParamMeta pm_smp(uint32_t loc, const char *aname) noexcept {
    ParamMeta pm;
    pm.kind = ParamKind::Sampler;
    pm.location = loc;
    pm.type_name = "sampler";
    pm.arg_name = aname;
    return pm;
}

inline ParamMeta pm_frag_in(const char *sem, const char *tname, const char *aname,
                            Interp interp = Interp::Perspective) noexcept {
    ParamMeta pm;
    pm.kind = ParamKind::FragmentInput;
    pm.interp = interp;
    pm.semantic = sem;
    pm.type_name = tname;
    pm.arg_name = aname;
    return pm;
}

inline OutputMeta om_pos() noexcept {
    OutputMeta om;
    om.kind = OutputKind::Position;
    om.invariant = true;
    om.type_name = "float4";
    om.arg_name = "pos";
    return om;
}

inline OutputMeta om_psize() noexcept {
    OutputMeta om;
    om.kind = OutputKind::PointSize;
    om.type_name = "float";
    om.arg_name = "psize";
    return om;
}

inline OutputMeta om_clip_dist(uint32_t count) noexcept {
    OutputMeta om;
    om.kind = OutputKind::ClipDistance;
    om.index = count;
    om.type_name = "float";
    om.arg_name = "clip";
    return om;
}

inline OutputMeta om_vout(const char *sem, const char *tname, const char *aname) noexcept {
    OutputMeta om;
    om.kind = OutputKind::VertexOutput;
    om.semantic = sem;
    om.type_name = tname;
    om.arg_name = aname;
    return om;
}

inline OutputMeta om_rt(uint32_t idx) noexcept {
    OutputMeta om;
    om.kind = OutputKind::RenderTarget;
    om.index = idx;
    om.type_name = "float4";
    om.arg_name = "color";
    return om;
}

inline OutputMeta om_depth() noexcept {
    OutputMeta om;
    om.kind = OutputKind::DepthAny;
    om.type_name = "float";
    om.arg_name = "depth";
    return om;
}

inline ValueId ab_load_buf(Module &m, Builder &b, ValueId ab, uint32_t id, uint32_t as) noexcept {
    return emit_buf_load(m, b, ab, 2u, m.c_i32(static_cast<int32_t>(id * 8u)),
                         m.ty_ptr(m.ty_i8(), as), 8u);
}

inline ValueId ab_load_tex2d(Module &m, Builder &b, ValueId ab, uint32_t id) noexcept {
    return emit_buf_load(m, b, ab, 2u, m.c_i32(static_cast<int32_t>(id * 8u)),
                         m.ty_tex2d_ptr(), 8u);
}

inline ValueId ab_load_texcube(Module &m, Builder &b, ValueId ab, uint32_t id) noexcept {
    return emit_buf_load(m, b, ab, 2u, m.c_i32(static_cast<int32_t>(id * 8u)),
                         m.ty_texcube_ptr(), 8u);
}

inline ValueId ab_load_tex3d(Module &m, Builder &b, ValueId ab, uint32_t id) noexcept {
    return emit_buf_load(m, b, ab, 2u, m.c_i32(static_cast<int32_t>(id * 8u)),
                         m.ty_tex3d_ptr(), 8u);
}

inline ValueId ab_load_smp(Module &m, Builder &b, ValueId ab, uint32_t id) noexcept {
    return emit_buf_load(m, b, ab, 2u, m.c_i32(static_cast<int32_t>(id * 8u)),
                         m.ty_sampler_ptr(), 8u);
}

inline ValueId fmin_s(Builder &b, ValueId a, ValueId c) noexcept {
    return b.air_binary("air.fmin.f32", a, c, true);
}
inline ValueId fmax_s(Builder &b, ValueId a, ValueId c) noexcept {
    return b.air_binary("air.fmax.f32", a, c, true);
}
inline ValueId fmin_v4(Builder &b, ValueId a, ValueId c) noexcept {
    return b.air_binary("air.fmin.v4f32", a, c, true);
}
inline ValueId fmax_v4(Builder &b, ValueId a, ValueId c) noexcept {
    return b.air_binary("air.fmax.v4f32", a, c, true);
}
inline ValueId sat_s(Module &m, Builder &b, ValueId x) noexcept {
    return fmin_s(b, fmax_s(b, x, m.c_float(0.0f)), m.c_float(1.0f));
}
inline ValueId sat_v4(Module &m, Builder &b, ValueId x) noexcept {
    return fmin_v4(b, fmax_v4(b, x, m.c_f4(0.0f, 0.0f, 0.0f, 0.0f)),
                   m.c_f4(1.0f, 1.0f, 1.0f, 1.0f));
}
inline ValueId v4_xyz(Builder &b, ValueId v) noexcept { return b.shuffle(v, v, {0u, 1u, 2u}); }
inline ValueId v4_xy(Builder &b, ValueId v) noexcept { return b.shuffle(v, v, {0u, 1u}); }
inline ValueId make_v4_3s(Builder &b, ValueId xyz, ValueId w) noexcept {
    return b.make_f4(b.extract_elt(xyz, 0u), b.extract_elt(xyz, 1u), b.extract_elt(xyz, 2u), w);
}
inline ValueId make_i2(Module &m, Builder &b, ValueId x, ValueId y) noexcept {
    return b.insert_elt(b.insert_elt(m.c_undef(m.ty_i2()), x, 0u), y, 1u);
}
inline ValueId mix_v4(Module &m, Builder &b, ValueId a, ValueId c, ValueId t) noexcept {
    ValueId inv = b.binop(Op::FSub, m.c_f4(1.0f, 1.0f, 1.0f, 1.0f), t);
    return b.binop(Op::FAdd, b.binop(Op::FMul, a, inv), b.binop(Op::FMul, c, t));
}
inline ValueId mat4_mul_v4(Module &m, Builder &b, ValueId ptr, uint32_t as,
                           ValueId off, ValueId v) noexcept {
    ValueId c0 = emit_buf_load(m, b, ptr, as, off, m.ty_f4(), 16u);
    ValueId c1 = emit_buf_load(m, b, ptr, as, b.binop(Op::Add, off, m.c_i32(16)), m.ty_f4(), 16u);
    ValueId c2 = emit_buf_load(m, b, ptr, as, b.binop(Op::Add, off, m.c_i32(32)), m.ty_f4(), 16u);
    ValueId c3 = emit_buf_load(m, b, ptr, as, b.binop(Op::Add, off, m.c_i32(48)), m.ty_f4(), 16u);
    ValueId r0 = b.binop(Op::FMul, c0, splat_scalar(m, b, b.extract_elt(v, 0u), 4u));
    ValueId r1 = b.binop(Op::FMul, c1, splat_scalar(m, b, b.extract_elt(v, 1u), 4u));
    ValueId r2 = b.binop(Op::FMul, c2, splat_scalar(m, b, b.extract_elt(v, 2u), 4u));
    ValueId r3 = b.binop(Op::FMul, c3, splat_scalar(m, b, b.extract_elt(v, 3u), 4u));
    return b.binop(Op::FAdd, b.binop(Op::FAdd, r0, r1), b.binop(Op::FAdd, r2, r3));
}
inline ValueId safe_norm3(Module &m, Builder &b, ValueId v) noexcept {
    ValueId lsq = emit_fdot(m, b, v, v, 3u);
    ValueId inv = b.air_unary("air.fast_rsqrt.f32", fmax_s(b, lsq, m.c_float(1e-20f)), true);
    ValueId nrm = b.binop(Op::FMul, v, splat_scalar(m, b, inv, 3u));
    return b.select(b.fcmp(FCmpPred::OGt, lsq, m.c_float(1e-20f)), nrm, m.c_zero(m.ty_f3()));
}

inline ValueId unpack_bgra8(Module &m, Builder &b, ValueId u32_val) noexcept {
    ValueId s = m.c_float(1.0f / 255.0f);
    ValueId m8 = m.c_i32(0xFF);
    auto lane = [&](int32_t sh) noexcept {
        ValueId v = sh ? b.binop(Op::LShr, u32_val, m.c_i32(sh)) : u32_val;
        return b.binop(Op::FMul, b.cast(Op::UIToFP, b.binop(Op::And, v, m8), m.ty_float()), s);
    };
    return b.make_f4(lane(16), lane(8), lane(0), lane(24));
}

bool    decode_fvf_layout(uint32_t fvf, VtxDeclLayout &out) noexcept;
bool    decode_vdecl_layout(const uint32_t *tokens, uint32_t dwords, VtxDeclLayout &out) noexcept;
ValueId emit_pull_vtx_attr(Module &m, Builder &b, ValueId ab, ValueId vs_u,
                           ValueId vid, const VtxAttr &attr) noexcept;
ValueId emit_fs_tail(Module &m, Builder &b, ValueId fs_u, ValueId col,
                     ValueId fog_v, const FfpKey &key) noexcept;

bool build_util_pair(UtilShaderKind kind, Module &vs_mod, Module &fs_mod) noexcept;
bool build_vs11_mod(const VtxDeclLayout &decl, const uint32_t *func, uint32_t dwords,
                    uint32_t clip_mask, Module &vs_mod) noexcept;
bool build_ps1x_mod(const uint32_t *func, uint32_t dwords, const FfpKey &tail,
                    Module &fs_mod) noexcept;
bool build_ffp_vs_mod(const FfpKey &key, const VtxDeclLayout &decl, Module &vs_mod) noexcept;
bool build_ffp_fs_mod(const FfpKey &key, Module &fs_mod) noexcept;

} // namespace d3d8::kit
#endif /* P_D3D8_KIT_MIR_HPP */
