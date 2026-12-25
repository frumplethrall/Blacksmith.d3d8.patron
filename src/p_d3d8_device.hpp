/*
 * d3d8.patron/src/p_d3d8_device.hpp
 * Metal 4 Device & SwapChain lifecycle manager with move-only RAII ForgeTexGuard
 * over Blacksmith Forge resource, display, sync, and window doorways.
 */
#ifndef P_D3D8_DEVICE_HPP
#define P_D3D8_DEVICE_HPP

#include "bs_forge_display_contract.h"
#include "bs_forge_frame_contract.h"
#include "bs_forge_resource_contract.h"
#include "bs_forge_sync_contract.h"
#include "bs_forge_window_contract.h"
#include "p_d3d8_caps.hpp"
#include "p_d3d8_raii.hpp"
#include "p_d3d8_wire.h"

#include <cstdint>

namespace d3d8 {

struct DeviceDeps {
    const bs_forge_resource_service_v1_t *res_svc;
    const bs_forge_frame_service_v1_t    *frame_svc;
    const bs_forge_display_service_v1_t  *disp_svc;
    const bs_forge_sync_service_v1_t     *sync_svc;
    const bs_forge_window_service_v1_t   *win_svc;
    const CapsOracle                     *caps;
};

class ForgeTexGuard final {
public:
    ForgeTexGuard() noexcept : res_(nullptr), sync_(nullptr), id_{} {}
    ForgeTexGuard(const bs_forge_resource_service_v1_t *res,
                  const bs_forge_sync_service_v1_t *sync, bs_tex_id id) noexcept
        : res_(res), sync_(sync), id_(id) {}
    ~ForgeTexGuard() noexcept { reset(); }

    ForgeTexGuard(const ForgeTexGuard &) = delete;
    ForgeTexGuard &operator=(const ForgeTexGuard &) = delete;
    ForgeTexGuard(ForgeTexGuard &&o) noexcept;
    ForgeTexGuard &operator=(ForgeTexGuard &&o) noexcept;

    bs_tex_id id() const noexcept { return id_; }
    bool valid() const noexcept { return BS_TEX_ID_IS_VALID(id_); }
    void reset() noexcept;

private:
    const bs_forge_resource_service_v1_t *res_;
    const bs_forge_sync_service_v1_t     *sync_;
    bs_tex_id                             id_;
};

class DeviceMgr final : NonCopyable {
public:
    static constexpr uint32_t kMaxDevices = 8u;
    static constexpr uint32_t kMaxSwapChains = 16u;

    explicit DeviceMgr(const DeviceDeps &deps) noexcept;
    ~DeviceMgr() noexcept;

    int create_device(const p_d3d8_wire_dev_create_req_t &req,
                      p_d3d8_wire_dev_rep_t &out) noexcept;
    int destroy_device(uint32_t dev_h) noexcept;
    int reset_device(const p_d3d8_wire_dev_reset_req_t &req,
                     p_d3d8_wire_dev_rep_t &out) noexcept;
    int present(const p_d3d8_wire_present_req_t &req) noexcept;
    int create_swapchain(const p_d3d8_wire_dev_reset_req_t &req,
                         p_d3d8_wire_dev_rep_t &out) noexcept;
    int destroy_swapchain(uint32_t dev_h, uint32_t sc_h) noexcept;
    int set_gamma(const p_d3d8_wire_gamma_t &req) noexcept;
    int get_gamma(uint32_t dev_h, uint32_t sc_h, p_d3d8_wire_gamma_t &out) noexcept;
    void add_default_pool_ref(uint32_t dev_h, int32_t delta) noexcept;

    using DestroyHookFn = void (*)(void *ctx, uint32_t dev_h) noexcept;
    void set_destroy_hook(DestroyHookFn fn, void *ctx) noexcept;
    void set_pre_present_hook(DestroyHookFn fn, void *ctx) noexcept;
    void set_reset_hook(DestroyHookFn fn, void *ctx) noexcept;
    bool has_device(uint32_t dev_h) noexcept;
    bool get_implicit_targets(uint32_t dev_h, bs_tex_id &out_bb, bs_tex_id &out_ds,
                              p_d3d8_wire_pp_t &out_pp) noexcept;
    int  set_active_targets(uint32_t dev_h, uint32_t rt_h, uint32_t ds_h,
                            uint32_t flags) noexcept;
    bool get_active_targets(uint32_t dev_h, uint32_t &out_rt, uint32_t &out_ds) noexcept;
    uint64_t next_commit_seq() noexcept;

private:
    struct SwapChainSlot {
        bool                active;
        bool                is_implicit;
        uint32_t            handle, dev_h, bb_h, ds_h;
        p_d3d8_wire_pp_t    pp;
        ForgeTexGuard       bb_tex;
        ForgeTexGuard       ds_tex;
        p_d3d8_wire_gamma_t gamma;
    };
    struct DeviceSlot {
        bool     active;
        uint32_t handle, sdk_version, behavior_flags, implicit_sc_h, default_live;
        uint32_t active_rt_h, active_ds_h;
        uint64_t frame_n;
    };

    int resolve_pp(p_d3d8_wire_pp_t &pp) const noexcept;
    int alloc_sc_targets(SwapChainSlot &sc) noexcept;
    DeviceSlot *find_dev(uint32_t dev_h) noexcept;
    SwapChainSlot *find_sc(uint32_t dev_h, uint32_t sc_h) noexcept;

    DeviceDeps    deps_;
    bs_lock_t     lock_;
    uint32_t      next_handle_;
    uint64_t      commit_seq_ = 0ull;
    DestroyHookFn destroy_hook_;
    void         *destroy_ctx_;
    DestroyHookFn flush_hook_ = nullptr;
    void         *flush_ctx_ = nullptr;
    DestroyHookFn reset_hook_ = nullptr;
    void         *reset_ctx_ = nullptr;
    DeviceSlot    devs_[kMaxDevices];
    SwapChainSlot scs_[kMaxSwapChains];
};

} // namespace d3d8

#endif /* P_D3D8_DEVICE_HPP */
