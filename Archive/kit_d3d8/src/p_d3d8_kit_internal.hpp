/*
 * d3d8.patron/kit_d3d8/src/p_d3d8_kit_internal.hpp
 * Private C++20 Neutral Op Helpers over SDK bs_smelter_ops_cpp.hpp.
 *
 * Strictly confined inside kit_d3d8/src/ behind extern "C" p_d3d8_kit_shader.h.
 * ZERO local compiler passes (Constitutional Gate #6), ZERO raw libc heap/mem calls,
 * ZERO Metal headers, ZERO mutable globals.
 */
#ifndef P_D3D8_KIT_INTERNAL_HPP
#define P_D3D8_KIT_INTERNAL_HPP

#include "p_d3d8_kit_shader.h"
#include "p_d3d8_bind.h"
#include "p_d3d8_shader_abi.h"

#include "bs_smelter_ops_cpp.hpp"

#include <stdint.h>

namespace p_d3d8_kit {

using bs::mir::BasicBlock;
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
using bs::mir::PhiIncoming;
using bs::mir::Stage;
using bs::mir::TypeId;
using bs::mir::ValueId;
using forge_air::emit_buf_load;
using forge_air::emit_buf_store;
using forge_air::emit_fdot;
using forge_air::emit_fneg;
using forge_air::splat_scalar;

/* ---- ParamMeta / OutputMeta Builders ---- */

inline ParamMeta pm_vid() {
    ParamMeta pm;
    pm.kind = ParamKind::VertexId; pm.type_name = "uint"; pm.arg_name = "vid";
    return pm;
}

inline ParamMeta pm_frag_pos() {
    ParamMeta pm;
    pm.kind = ParamKind::Position; pm.type_name = "float4"; pm.arg_name = "pos";
    return pm;
}

inline ParamMeta pm_point_coord() {
    ParamMeta pm;
    pm.kind = ParamKind::PointCoord; pm.type_name = "float2"; pm.arg_name = "pcoord";
    return pm;
}

inline ParamMeta pm_buf(uint32_t loc, uint32_t as, bool writable, uint32_t esz, uint32_t eal,
                        const char *tname, const char *aname) {
    ParamMeta pm;
    pm.kind = ParamKind::Buffer; pm.location = loc; pm.addrspace = as;
    pm.writable = writable; pm.elem_size = esz; pm.elem_align = eal;
    pm.type_name = tname; pm.arg_name = aname;
    return pm;
}

inline ParamMeta pm_argbuf(uint32_t loc) {
    return pm_buf(loc, 2u, false, 8u, 8u, "ulong", "d3d8_ab");
}

inline ParamMeta pm_tex2d(uint32_t loc, uint8_t access, const char *tname, const char *aname) {
    ParamMeta pm;
    pm.kind = ParamKind::Texture2D; pm.location = loc; pm.tex_access = access;
    pm.type_name = tname; pm.arg_name = aname;
    return pm;
}

inline ParamMeta pm_smp(uint32_t loc, const char *aname) {
    ParamMeta pm;
    pm.kind = ParamKind::Sampler; pm.location = loc;
    pm.type_name = "sampler"; pm.arg_name = aname;
    return pm;
}

inline ParamMeta pm_frag_in(const char *sem, const char *tname, const char *aname,
                            Interp interp = Interp::Perspective) {
    ParamMeta pm;
    pm.kind = ParamKind::FragmentInput; pm.interp = interp;
    pm.semantic = sem; pm.type_name = tname; pm.arg_name = aname;
    return pm;
}

inline ParamMeta pm_rt_in(uint32_t loc) {
    ParamMeta pm;
    pm.kind = ParamKind::RenderTargetIn; pm.location = loc;
    pm.type_name = "float4"; pm.arg_name = "dst_c0";
    return pm;
}

inline OutputMeta om_pos() {
    OutputMeta om;
    om.kind = OutputKind::Position; om.invariant = true;
    om.type_name = "float4"; om.arg_name = "pos";
    return om;
}

inline OutputMeta om_psize() {
    OutputMeta om;
    om.kind = OutputKind::PointSize; om.type_name = "float"; om.arg_name = "psize";
    return om;
}

inline OutputMeta om_clip_dist(uint32_t count) {
    OutputMeta om;
    om.kind = OutputKind::ClipDistance; om.index = count;
    om.type_name = "float"; om.arg_name = "clip";
    return om;
}

inline OutputMeta om_vout(const char *sem, const char *tname, const char *aname) {
    OutputMeta om;
    om.kind = OutputKind::VertexOutput; om.semantic = sem;
    om.type_name = tname; om.arg_name = aname;
    return om;
}

inline OutputMeta om_rt(uint32_t idx) {
    OutputMeta om;
    om.kind = OutputKind::RenderTarget; om.index = idx;
    om.type_name = "float4"; om.arg_name = "color";
    return om;
}

inline OutputMeta om_depth() {
    OutputMeta om;
    om.kind = OutputKind::DepthAny; om.type_name = "float"; om.arg_name = "depth";
    return om;
}

/* ---- Tongs Tier-2 Argument Buffer Slot Loaders ---- */

inline ValueId ab_load_buf(Module &mod, Builder &b, ValueId ab_ptr, uint32_t arg_id, uint32_t as) {
    return emit_buf_load(mod, b, ab_ptr, 2u, mod.c_i32((int32_t)(arg_id * 8u)),
                         mod.ty_ptr(mod.ty_i8(), as), 8u);
}

inline ValueId ab_load_tex2d(Module &mod, Builder &b, ValueId ab_ptr, uint32_t arg_id) {
    return emit_buf_load(mod, b, ab_ptr, 2u, mod.c_i32((int32_t)(arg_id * 8u)),
                         mod.ty_tex2d_ptr(), 8u);
}

inline ValueId ab_load_texcube(Module &mod, Builder &b, ValueId ab_ptr, uint32_t arg_id) {
    return emit_buf_load(mod, b, ab_ptr, 2u, mod.c_i32((int32_t)(arg_id * 8u)),
                         mod.ty_texcube_ptr(), 8u);
}

inline ValueId ab_load_tex3d(Module &mod, Builder &b, ValueId ab_ptr, uint32_t arg_id) {
    return emit_buf_load(mod, b, ab_ptr, 2u, mod.c_i32((int32_t)(arg_id * 8u)),
                         mod.ty_tex3d_ptr(), 8u);
}

inline ValueId ab_load_smp(Module &mod, Builder &b, ValueId ab_ptr, uint32_t arg_id) {
    return emit_buf_load(mod, b, ab_ptr, 2u, mod.c_i32((int32_t)(arg_id * 8u)),
                         mod.ty_sampler_ptr(), 8u);
}

/* ---- Scalar & Vector Math Helpers ---- */

inline ValueId fmin_s(Builder &b, ValueId a, ValueId c) { return b.air_binary("air.fmin.f32", a, c, true); }
inline ValueId fmax_s(Builder &b, ValueId a, ValueId c) { return b.air_binary("air.fmax.f32", a, c, true); }
inline ValueId fmin_v4(Builder &b, ValueId a, ValueId c) { return b.air_binary("air.fmin.v4f32", a, c, true); }
inline ValueId fmax_v4(Builder &b, ValueId a, ValueId c) { return b.air_binary("air.fmax.v4f32", a, c, true); }
inline ValueId fmin_v3(Builder &b, ValueId a, ValueId c) { return b.air_binary("air.fmin.v3f32", a, c, true); }
inline ValueId fmax_v3(Builder &b, ValueId a, ValueId c) { return b.air_binary("air.fmax.v3f32", a, c, true); }

inline ValueId sat_s(Module &mod, Builder &b, ValueId x) {
    return fmin_s(b, fmax_s(b, x, mod.c_float(0.0f)), mod.c_float(1.0f));
}

inline ValueId sat_v3(Module &mod, Builder &b, ValueId x) {
    ValueId z = splat_scalar(mod, b, mod.c_float(0.0f), 3u);
    ValueId o = splat_scalar(mod, b, mod.c_float(1.0f), 3u);
    return fmin_v3(b, fmax_v3(b, x, z), o);
}

inline ValueId sat_v4(Module &mod, Builder &b, ValueId x) {
    return fmin_v4(b, fmax_v4(b, x, mod.c_f4(0.0f, 0.0f, 0.0f, 0.0f)),
                   mod.c_f4(1.0f, 1.0f, 1.0f, 1.0f));
}

inline ValueId v4_xyz(Builder &b, ValueId v) { return b.shuffle(v, v, {0u, 1u, 2u}); }
inline ValueId v4_xy(Builder &b, ValueId v)  { return b.shuffle(v, v, {0u, 1u}); }

inline ValueId make_v4_from_v3_s(Builder &b, ValueId xyz, ValueId w) {
    return b.make_f4(b.extract_elt(xyz, 0u), b.extract_elt(xyz, 1u), b.extract_elt(xyz, 2u), w);
}

inline ValueId make_i2(Module &mod, Builder &b, ValueId x, ValueId y) {
    ValueId v = b.insert_elt(mod.c_undef(mod.ty_i2()), x, 0u);
    return b.insert_elt(v, y, 1u);
}

inline ValueId mix_v4(Module &mod, Builder &b, ValueId a, ValueId c, ValueId t_v4) {
    ValueId one = mod.c_f4(1.0f, 1.0f, 1.0f, 1.0f);
    return b.binop(Op::FAdd, b.binop(Op::FMul, a, b.binop(Op::FSub, one, t_v4)),
                   b.binop(Op::FMul, c, t_v4));
}

inline ValueId mix_v3(Module &mod, Builder &b, ValueId a, ValueId c, ValueId t_s) {
    ValueId tv = splat_scalar(mod, b, t_s, 3u);
    ValueId ov = splat_scalar(mod, b, mod.c_float(1.0f), 3u);
    return b.binop(Op::FAdd, b.binop(Op::FMul, a, b.binop(Op::FSub, ov, tv)),
                   b.binop(Op::FMul, c, tv));
}

/* Column-major load of 4x4 matrix stored at byte_off: M * v (matches row-major D3DMATRIX) */
inline ValueId mat4_mul_v4(Module &mod, Builder &b, ValueId u_ptr, uint32_t as,
                           ValueId byte_off, ValueId v) {
    ValueId c0 = emit_buf_load(mod, b, u_ptr, as, byte_off, mod.ty_f4(), 16u);
    ValueId c1 = emit_buf_load(mod, b, u_ptr, as, b.binop(Op::Add, byte_off, mod.c_i32(16)), mod.ty_f4(), 16u);
    ValueId c2 = emit_buf_load(mod, b, u_ptr, as, b.binop(Op::Add, byte_off, mod.c_i32(32)), mod.ty_f4(), 16u);
    ValueId c3 = emit_buf_load(mod, b, u_ptr, as, b.binop(Op::Add, byte_off, mod.c_i32(48)), mod.ty_f4(), 16u);
    ValueId r0 = b.binop(Op::FMul, c0, splat_scalar(mod, b, b.extract_elt(v, 0u), 4u));
    ValueId r1 = b.binop(Op::FMul, c1, splat_scalar(mod, b, b.extract_elt(v, 1u), 4u));
    ValueId r2 = b.binop(Op::FMul, c2, splat_scalar(mod, b, b.extract_elt(v, 2u), 4u));
    ValueId r3 = b.binop(Op::FMul, c3, splat_scalar(mod, b, b.extract_elt(v, 3u), 4u));
    return b.binop(Op::FAdd, b.binop(Op::FAdd, r0, r1), b.binop(Op::FAdd, r2, r3));
}

inline ValueId mat3_mul_v3(Module &mod, Builder &b, ValueId u_ptr, uint32_t as,
                           ValueId byte_off, ValueId v) {
    ValueId v4 = make_v4_from_v3_s(b, v, mod.c_float(0.0f));
    return v4_xyz(b, mat4_mul_v4(mod, b, u_ptr, as, byte_off, v4));
}

inline ValueId safe_norm3(Module &mod, Builder &b, ValueId v) {
    ValueId lsq = emit_fdot(mod, b, v, v, 3u);
    ValueId inv = b.air_unary("air.fast_rsqrt.f32", fmax_s(b, lsq, mod.c_float(1e-20f)), true);
    ValueId nrm = b.binop(Op::FMul, v, splat_scalar(mod, b, inv, 3u));
    ValueId ok  = b.fcmp(FCmpPred::OGt, lsq, mod.c_float(1e-20f));
    return b.select(ok, nrm, mod.c_zero(mod.ty_f3()));
}

/* ---- Utility & FFP Module Builders ---- */

bool build_util_pair(uint32_t pipe_kind, Module &vs_mod, Module &fs_mod);

}  // namespace p_d3d8_kit

#endif /* P_D3D8_KIT_INTERNAL_HPP */
