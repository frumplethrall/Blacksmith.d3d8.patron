/*
 * d3d8.patron/src/p_d3d8_resources.hpp
 * Metal 4 opaque Resource & Pool manager (DEFAULT / MANAGED / SYSTEMMEM) for
 * Direct3D 8 buffers, 2D/Cube/Volume textures, surfaces, copies, and palettes.
 */
#ifndef P_D3D8_RESOURCES_HPP
#define P_D3D8_RESOURCES_HPP

#include "bs_bellows_mem_cpp.hpp"
#include "bs_forge_display_contract.h"
#include "bs_forge_frame_contract.h"
#include "bs_forge_resource_contract.h"
#include "bs_forge_sync_contract.h"
#include "p_d3d8_device.hpp"
#include "p_d3d8_palette.hpp"
#include "p_d3d8_raii.hpp"
#include "p_d3d8_wire.h"

#include <cstdint>

namespace d3d8 {

struct ResourceDeps {
    const bs_forge_resource_service_v1_t *res_svc;
    const bs_forge_frame_service_v1_t    *frame_svc;
    const bs_forge_display_service_v1_t  *disp_svc;
    const bs_forge_sync_service_v1_t     *sync_svc;
    DeviceMgr                            *devs;
};

class ForgeBufGuard final {
public:
    ForgeBufGuard() noexcept : res_(nullptr), sync_(nullptr), id_{} {}
    ForgeBufGuard(const bs_forge_resource_service_v1_t *res,
                  const bs_forge_sync_service_v1_t *sync, bs_buf_id id) noexcept
        : res_(res), sync_(sync), id_(id) {}
    ~ForgeBufGuard() noexcept { reset(); }

    ForgeBufGuard(const ForgeBufGuard &) = delete;
    ForgeBufGuard &operator=(const ForgeBufGuard &) = delete;
    ForgeBufGuard(ForgeBufGuard &&o) noexcept;
    ForgeBufGuard &operator=(ForgeBufGuard &&o) noexcept;

    bs_buf_id id() const noexcept { return id_; }
    bool valid() const noexcept { return BS_BUF_ID_IS_VALID(id_); }
    void reset() noexcept;

private:
    const bs_forge_resource_service_v1_t *res_;
    const bs_forge_sync_service_v1_t     *sync_;
    bs_buf_id                             id_;
};

struct BufInfo {
    bs_buf_id id{};
    uint32_t  byte_size{}, format{}, fvf{}, is_index{};
};

struct TexInfo {
    bs_tex_id id{};
    uint32_t  kind{}, format{}, mtl_fmt{}, width{}, height{};
};

class ResourceMgr final : NonCopyable {
public:
    explicit ResourceMgr(const ResourceDeps &deps) noexcept;
    ~ResourceMgr() noexcept;

    int create_buf(const p_d3d8_wire_buf_create_req_t &req, p_d3d8_wire_res_rep_t &out) noexcept;
    int destroy_buf(uint32_t dev_h, uint32_t buf_h) noexcept;
    int upload_buf(const p_d3d8_wire_buf_upload_req_t &req) noexcept;

    int create_tex(const p_d3d8_wire_tex_create_req_t &req, p_d3d8_wire_res_rep_t &out) noexcept;
    int destroy_tex(uint32_t dev_h, uint32_t tex_h) noexcept;
    int upload_tex(const p_d3d8_wire_tex_upload_req_t &req) noexcept;
    int copy_rects(const p_d3d8_wire_tex_copy_req_t &req) noexcept;

    int set_palette(const p_d3d8_wire_palette_t &req) noexcept;
    int get_palette(uint32_t dev_h, uint32_t idx, p_d3d8_wire_palette_t &out) noexcept;
    int bind_palette(uint32_t dev_h, uint32_t idx, uint32_t set_flag, uint32_t &out_cur) noexcept;
    int set_rt(const p_d3d8_wire_rt_set_req_t &req) noexcept;

    void      destroy_device_resources(uint32_t dev_h) noexcept;
    bs_buf_id lookup_buf(uint32_t dev_h, uint32_t buf_h) noexcept;
    bs_tex_id lookup_tex(uint32_t dev_h, uint32_t tex_h) noexcept;
    bool      get_buf_info(uint32_t dev_h, uint32_t buf_h, BufInfo &out) noexcept;
    bool      get_tex_info(uint32_t dev_h, uint32_t tex_h, TexInfo &out) noexcept;
    int       read_buf_cpu(uint32_t dev_h, uint32_t buf_h, uint32_t off,
                           void *dst, uint32_t bytes) noexcept;
    int       write_buf_cpu(uint32_t dev_h, uint32_t buf_h, uint32_t off,
                            const void *src, uint32_t bytes) noexcept;
    void      set_pre_copy_hook(DeviceMgr::DestroyHookFn fn, void *ctx) noexcept;
    void      unpin_device_targets(uint32_t dev_h) noexcept;

private:
    struct BufEntry;
    struct TexEntry;

    BufEntry *find_buf(uint32_t dev_h, uint32_t h) noexcept;
    TexEntry *find_tex(uint32_t dev_h, uint32_t h) noexcept;
    void      pin_tex_locked(uint32_t dev_h, uint32_t h) noexcept;
    void      unpin_tex_locked(uint32_t dev_h, uint32_t h) noexcept;
    int       upload_tex_locked(TexEntry &tex, const p_d3d8_wire_tex_upload_req_t &req) noexcept;
    int       blit_buf_to_tex(const TexEntry &tex, const void *src, uint32_t src_bytes,
                              const p_d3d8_wire_tex_upload_req_t &req, uint32_t dst_pitch) noexcept;
    int       blit_tex_to_tex(bs_tex_id src, bs_tex_id dst,
                              const p_d3d8_wire_tex_copy_req_t &req) noexcept;

    ResourceDeps                     deps_;
    bs_lock_t                        lock_;
    uint32_t                         next_handle_;
    bs_mem::Vec<bs_mem::Unique<BufEntry>> bufs_;
    bs_mem::Vec<bs_mem::Unique<TexEntry>> texs_;
    PaletteBank                           pals_;
    DeviceMgr::DestroyHookFn              copy_hook_ = nullptr;
    void                                 *copy_ctx_ = nullptr;
};

} // namespace d3d8

#endif /* P_D3D8_RESOURCES_HPP */
