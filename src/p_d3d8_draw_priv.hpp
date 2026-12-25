/*
 * d3d8.patron/src/p_d3d8_draw_priv.hpp
 * Internal DrawEngine cache keys, per-device pass/encoder context, Tongs
 * binding state, and transient ring definitions shared across draw modules.
 */
#ifndef P_D3D8_DRAW_PRIV_HPP
#define P_D3D8_DRAW_PRIV_HPP

#include "bs_forge_binding_contract.h"
#include "p_d3d8_draw.hpp"
#include "p_d3d8_device.hpp"
#include "p_d3d8_resources.hpp"
#include "p_d3d8_shaders.hpp"
#include "p_d3d8_state.hpp"
namespace d3d8 {
inline constexpr uint32_t kArgBufBytes    = 384u;
inline constexpr uint32_t kTongsFrameBytes = 4u * 1024u * 1024u;
struct PassTargets {
    bs_tex_id color_tex{};
    bs_tex_id depth_tex{};
    uint32_t  color_fmt{}, depth_fmt{}, width{}, height{};
};
struct DrawOverride {
    bs_buf_id vtx0_buf{};
    uint32_t  vtx0_off{}, vtx0_stride{};
};

struct PsoKey {
    uint64_t vs_lib_raw, fs_lib_raw;
    uint32_t color_fmt, depth_fmt, sample_count;
    uint32_t blend_enable, blend_factors, write_mask, pso_flags;
};

struct PsoEntry {
    PsoKey    key{};
    bs_pso_id id{};
};

struct DsEntry {
    bs_core_ds_stencil_desc_t desc{};
    bs_ds_id                  id{};
};

struct SmpEntry {
    uint32_t  min_mag{}, addr{}, bias_bits{}, min_bits{}, max_bits{};
    bs_smp_id id{};
};

struct PatchEntry {
    uint32_t dev_h{}, handle{}, kind{}, start_vtx{};
    uint32_t width{}, height{}, stride{}, basis{}, order{};
};

struct DevDrawCtx {
    uint32_t                dev_h{};
    bool                    in_scene{}, enc_open{}, pass_open{}, has_work{};
    struct bs_core_cmd_enc *enc = nullptr;
    PassTargets             pass{};
    bool                    pend_clr_c{}, pend_clr_d{}, pend_clr_s{};
    float                   clr_rgba[4]{};
    float                   clr_z = 1.0f;
    uint32_t                clr_stencil = 0u;
};

struct DrawEngine::Impl {
    bs_tongs_t                    *tongs = nullptr;
    bs_forge_binding_contract_v1_t bind_vt{};
    bs_tongs_stream_t             *tongs_stream = nullptr;
    bool                           gpu_ready = false;
    bs_tex_id                      white_tex_2d{};
    uint32_t                       frame_counter = 0u;
    bs_mem::Vec<bs_mem::Unique<PsoEntry>>   psos;
    bs_mem::Vec<bs_mem::Unique<DsEntry>>    dss;
    bs_mem::Vec<bs_mem::Unique<SmpEntry>>   smps;
    bs_mem::Vec<bs_mem::Unique<DevDrawCtx>> devs;
    bs_mem::Vec<bs_mem::Unique<PatchEntry>> patches;

    uint64_t    retire_serial(const DrawDeps &d) const noexcept;
    bool        ensure_gpu_init(const DrawDeps &d) noexcept;
    bool        tongs_upload(const DrawDeps &d, const void *src, uint32_t bytes,
                             bs_buf_id &out_buf, uint32_t &out_off) noexcept;
    bs_pso_id   get_pso(const DrawDeps &d, const PsoKey &k,
                        const char *vs_e, const char *fs_e) noexcept;
    bs_ds_id    get_ds(const DrawDeps &d, const bs_core_ds_stencil_desc_t &desc) noexcept;
    bs_smp_id   get_smp(const DrawDeps &d, const bs_core_sampler_desc_t &desc) noexcept;
    DevDrawCtx *find_or_create_dev(const DrawDeps &d, uint32_t dev_h) noexcept;
    bool        resolve_targets(const DrawDeps &d, uint32_t dev_h, PassTargets &out) noexcept;
    void        flush_dev_locked(const DrawDeps &d, DevDrawCtx &ctx) noexcept;
};

} // namespace d3d8

#endif /* P_D3D8_DRAW_PRIV_HPP */
