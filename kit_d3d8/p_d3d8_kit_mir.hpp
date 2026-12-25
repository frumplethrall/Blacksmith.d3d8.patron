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

} // namespace d3d8::kit
#endif /* P_D3D8_KIT_MIR_HPP */
