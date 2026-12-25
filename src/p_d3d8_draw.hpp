/*
 * d3d8.patron/src/p_d3d8_draw.hpp
 * Opaque Metal 4 Direct3D 8 draw engine: PSO/DS/sampler caches, Tongs Tier-2
 * 45-slot argument buffer binding, Anvil render passes, clears, draws,
 * triangle-fan expansion, ProcessVertices, patches, and RT readback.
 */
#ifndef P_D3D8_DRAW_HPP
#define P_D3D8_DRAW_HPP

#include "bs_bellows_mem_cpp.hpp"
#include "bs_forge_display_contract.h"
#include "bs_forge_frame_contract.h"
#include "bs_forge_pso_contract.h"
#include "bs_forge_resource_contract.h"
#include "bs_forge_runtime_contract.h"
#include "bs_forge_sync_contract.h"
#include "p_d3d8_raii.hpp"
#include "p_d3d8_wire.h"

#include <cstdint>

namespace d3d8 {

class DeviceMgr;
class ResourceMgr;
class ShaderMgr;
class StateMgr;
struct DrawImpl;

struct DrawDeps {
    const bs_forge_services_v1_t         *forge_svc;
    const bs_forge_pso_service_v1_t      *pso_svc;
    const bs_forge_frame_service_v1_t    *frame_svc;
    const bs_forge_resource_service_v1_t *res_svc;
    const bs_forge_display_service_v1_t  *disp_svc;
    const bs_forge_sync_service_v1_t     *sync_svc;
    DeviceMgr                            *devs;
    ResourceMgr                          *res;
    ShaderMgr                            *shaders;
    StateMgr                             *state;
};

class DrawEngine final : NonCopyable {
public:
    explicit DrawEngine(const DrawDeps &deps) noexcept;
    ~DrawEngine() noexcept;

    int  scene_begin(uint32_t dev_h) noexcept;
    int  scene_end(uint32_t dev_h) noexcept;
    int  clear(const p_d3d8_wire_clear_req_t &req) noexcept;
    int  draw_prim(const p_d3d8_wire_draw_req_t &req) noexcept;
    int  draw_indexed(const p_d3d8_wire_draw_req_t &req) noexcept;
    int  draw_prim_up(const p_d3d8_wire_draw_up_req_t &req) noexcept;
    int  draw_indexed_up(const p_d3d8_wire_draw_up_req_t &req) noexcept;
    int  process_vertices(const p_d3d8_wire_proc_vtx_req_t &req) noexcept;
    int  patch_draw(const p_d3d8_wire_patch_req_t &req) noexcept;
    int  readback_rt(const p_d3d8_wire_readback_req_t &req) noexcept;
    void flush_device(uint32_t dev_h) noexcept;
    void destroy_device_draw(uint32_t dev_h) noexcept;

private:
    DrawDeps                 deps_;
    mutable bs_lock_t        lock_;
    bs_mem::Unique<DrawImpl> impl_;
};

} // namespace d3d8

#endif /* P_D3D8_DRAW_HPP */
