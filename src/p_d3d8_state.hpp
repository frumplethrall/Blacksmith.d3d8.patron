/*
 * d3d8.patron/src/p_d3d8_state.hpp
 * Opaque table-driven Direct3D 8.0/8.1 device state, transform, lighting,
 * texture-stage, sampler, and state-block manager.
 */
#ifndef P_D3D8_STATE_HPP
#define P_D3D8_STATE_HPP

#include "bs_bellows_mem_cpp.hpp"
#include "bs_core_abi.h"
#include "p_d3d8_raii.hpp"
#include "p_d3d8_shader_abi.hpp"
#include "p_d3d8_wire.h"

#include <cstdint>

namespace d3d8 {

class DeviceMgr;

struct StateDeps {
    DeviceMgr *devs;
};

struct DrawStateInput {
    uint32_t dev_h, rt_w, rt_h, fvf_or_vs, has_depth, prim_type;
    uint8_t  tex_kinds[kMaxStages];
};

struct ResolvedDrawState {
    FfpKey                     ffp_key{};
    FfpVsUniforms              vs_u{};
    FfpFsUniforms              fs_u{};
    bs_core_sampler_desc_t     samplers[kMaxStages]{};
    bs_core_ds_stencil_desc_t  ds_desc{};
    bs_core_viewport_scissor_t vp_sc{};
    bs_core_raster_state_t     raster{};
    uint32_t                   blend_enable{};
    uint32_t                   blend_factors{};
    uint32_t                   write_mask{};
    uint32_t                   stencil_ref{};
    uint32_t                   tex_h[kMaxStages]{};
    uint32_t                   vb_h[kMaxStages]{};
    uint32_t                   vb_stride[kMaxStages]{};
    uint32_t                   ib_h{};
    uint32_t                   base_vtx{};
    uint32_t                   patch_segs_bits{};
    uint32_t                   palette_count{};
};

class StateMgr final : NonCopyable {
public:
    explicit StateMgr(const StateDeps &deps) noexcept;
    ~StateMgr() noexcept;

    int  set_rs(const p_d3d8_wire_rs_req_t &req) noexcept;
    int  get_rs(const p_d3d8_wire_rs_req_t &req, uint32_t &out_val) noexcept;
    int  set_tss(const p_d3d8_wire_tss_req_t &req) noexcept;
    int  get_tss(const p_d3d8_wire_tss_req_t &req, uint32_t &out_val) noexcept;
    int  set_xform(const p_d3d8_wire_xform_req_t &req) noexcept;
    int  get_xform(const p_d3d8_wire_xform_req_t &req, p_d3d8_wire_xform_req_t &out) noexcept;
    int  set_viewport(const p_d3d8_wire_viewport_t &req) noexcept;
    int  get_viewport(uint32_t dev_h, p_d3d8_wire_viewport_t &out) noexcept;
    int  set_material(const p_d3d8_wire_material_t &req) noexcept;
    int  get_material(uint32_t dev_h, p_d3d8_wire_material_t &out) noexcept;
    int  set_light(const p_d3d8_wire_light_t &req) noexcept;
    int  get_light(uint32_t dev_h, uint32_t index, p_d3d8_wire_light_t &out) noexcept;
    int  light_enable(const p_d3d8_wire_rs_req_t &req, uint32_t &out_val) noexcept;
    int  set_clip_plane(const p_d3d8_wire_clip_plane_t &req) noexcept;
    int  get_clip_plane(uint32_t dev_h, uint32_t index, p_d3d8_wire_clip_plane_t &out) noexcept;
    int  bind_tex(const p_d3d8_wire_tss_req_t &req, uint32_t &out_val) noexcept;
    int  set_stream(const p_d3d8_wire_stream_req_t &req, p_d3d8_wire_stream_req_t &out) noexcept;
    int  set_indices(const p_d3d8_wire_stream_req_t &req, p_d3d8_wire_stream_req_t &out) noexcept;
    int  state_block_cmd(const p_d3d8_wire_rs_req_t &req, uint32_t &out_val) noexcept;
    int  validate_device(uint32_t dev_h, uint32_t &passes_out) noexcept;
    void get_bound_textures(uint32_t dev_h, uint32_t out_tex[kMaxStages]) noexcept;
    int  build_draw_state(const DrawStateInput &in, ResolvedDrawState &out) noexcept;
    uint32_t copy_world_palette(uint32_t dev_h, float *dst_mat4, uint32_t max_mats) noexcept;
    void destroy_device_state(uint32_t dev_h) noexcept;

private:
    struct Impl;

    DeviceMgr           *devs_;
    mutable bs_lock_t    lock_;
    bs_mem::Unique<Impl> impl_;
};

} // namespace d3d8

#endif /* P_D3D8_STATE_HPP */
