/*
 * d3d8.patron/src/p_d3d8_shaders.hpp
 * Opaque Direct3D 8 shader manager owning ShaderKit (Smelter AIR compiler),
 * live Metal 4 MTLLibrary handles (via forge.shader.v1), custom vs_1_1 / ps_1_x
 * slots, per-device constant banks, and cached utility / FFP library pairs.
 */
#ifndef P_D3D8_SHADERS_HPP
#define P_D3D8_SHADERS_HPP

#include "bs_bellows_mem_cpp.hpp"
#include "bs_forge_shader_contract.h"
#include "bs_forge_sync_contract.h"
#include "p_d3d8_kit.hpp"
#include "p_d3d8_raii.hpp"
#include "p_d3d8_shader_abi.hpp"
#include "p_d3d8_wire.h"

#include <cstdint>

namespace d3d8 {

class DeviceMgr;

struct ShaderDeps {
    const bs_forge_shader_service_v1_t *shader;
    const bs_forge_sync_service_v1_t   *sync;
    DeviceMgr                          *devs;
};

struct LibPair {
    bs_lib_id vs_lib{};
    bs_lib_id fs_lib{};
};

struct ResolvedShaders {
    bs_lib_id   vs_lib{};
    bs_lib_id   fs_lib{};
    const char *vs_entry = nullptr;
    const char *fs_entry = nullptr;
    uint32_t    active_vs = 0u;
    uint32_t    active_ps = 0u;
    bool        is_custom_vs = false;
    bool        is_custom_ps = false;
    float       vs_c[kMaxVsConsts * 4u]{};
    float       ps_c[kMaxPsConsts * 4u]{};
};

class ShaderMgr final : NonCopyable {
public:
    explicit ShaderMgr(const ShaderDeps &deps) noexcept;
    ~ShaderMgr() noexcept;

    int create_vs(const p_d3d8_wire_vs_create_req_t &req, p_d3d8_wire_res_rep_t &out) noexcept;
    int destroy_vs(uint32_t dev_h, uint32_t vs_h) noexcept;
    int create_ps(const p_d3d8_wire_ps_create_req_t &req, p_d3d8_wire_res_rep_t &out) noexcept;
    int destroy_ps(uint32_t dev_h, uint32_t ps_h) noexcept;
    int set_vs_const(const p_d3d8_wire_shader_const_t &req) noexcept;
    int get_vs_const(const p_d3d8_wire_const_get_req_t &req,
                     p_d3d8_wire_shader_const_t &out) noexcept;
    int set_ps_const(const p_d3d8_wire_shader_const_t &req) noexcept;
    int get_ps_const(const p_d3d8_wire_const_get_req_t &req,
                     p_d3d8_wire_shader_const_t &out) noexcept;
    int bind_vs(uint32_t dev_h, uint32_t vs_h, uint32_t do_set, uint32_t &cur_out) noexcept;
    int bind_ps(uint32_t dev_h, uint32_t ps_h, uint32_t do_set, uint32_t &cur_out) noexcept;
    int warm_shaders(const p_d3d8_wire_shader_warm_req_t &req,
                     p_d3d8_wire_status_rep_t &out) noexcept;
    void destroy_device_shaders(uint32_t dev_h) noexcept;

    int      ensure_util_libs() noexcept;
    int      ensure_ffp_pair(const FfpKey &key, const VtxDeclLayout *custom_decl,
                             LibPair &out) noexcept;
    uint32_t active_vs_handle(uint32_t dev_h) noexcept;
    int      resolve_draw_shaders(uint32_t dev_h, const FfpKey &ffp_key,
                                  const uint8_t tex_kinds[kMaxStages],
                                  ResolvedShaders &out) noexcept;
    int      get_util_pair(UtilShaderKind kind, LibPair &out) noexcept;

private:
    struct Impl;

    uint64_t  retire_serial() const noexcept;
    bs_lib_id submit_air_lib(const bs_mem::Vec<uint8_t> &air) const noexcept;
    void      release_lib(bs_lib_id &lid) const noexcept;
    void      release_ps_slot_libs(size_t idx) const noexcept;
    int       resolve_ps_variant(uint32_t dev_h, uint32_t ps_h, const FfpKey &ffp_key,
                                 const uint8_t tex_kinds[kMaxStages],
                                 bs_lib_id &out_lib) noexcept;

    const bs_forge_shader_service_v1_t *shader_;
    const bs_forge_sync_service_v1_t   *sync_;
    DeviceMgr                          *devs_;
    ShaderKit                           kit_;
    mutable bs_lock_t                   lock_;
    bs_mem::Unique<Impl>                impl_;
};

} // namespace d3d8

#endif /* P_D3D8_SHADERS_HPP */
