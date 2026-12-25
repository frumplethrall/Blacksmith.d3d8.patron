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

} // namespace d3d8::kit
#endif /* P_D3D8_KIT_MIR_HPP */
