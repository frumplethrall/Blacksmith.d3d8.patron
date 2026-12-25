/*
 * d3d8.patron/src/p_d3d8_draw_cache.cpp
 * DrawEngine lifecycle, Tongs transient GPU ring uploads, 1x1 white fallback
 * texture, and Metal 4 PSO / Depth-Stencil / Sampler caches.
 */
#include "p_d3d8_draw_priv.hpp"
#include "p_d3d8_formats.hpp"
#include <utility>

namespace d3d8 {

DrawEngine::DrawEngine(const DrawDeps &deps) noexcept
    : deps_(deps), lock_(BS_LOCK_INIT), impl_(bs_mem::make_unique<Impl>()) {}

DrawEngine::~DrawEngine() noexcept {
    if (!impl_) return;
    if (deps_.sync_svc && deps_.sync_svc->vt && deps_.sync_svc->vt->wait_idle) {
        deps_.sync_svc->vt->wait_idle(deps_.sync_svc->sync, 2000u);
    }
    uint64_t ser = impl_->retire_serial(deps_);
    for (size_t i = 0u; i < impl_->devs.size(); ++i) {
        if (impl_->devs[i] && impl_->devs[i]->enc && deps_.frame_svc && deps_.frame_svc->vt) {
            deps_.frame_svc->vt->enc_destroy(impl_->devs[i]->enc);
            impl_->devs[i]->enc = nullptr;
        }
    }
    if (deps_.pso_svc && deps_.pso_svc->vt) {
        for (size_t i = 0u; i < impl_->psos.size(); ++i) {
            if (impl_->psos[i] && BS_PSO_ID_IS_VALID(impl_->psos[i]->id))
                deps_.pso_svc->vt->destroy_pso(deps_.pso_svc->shader, impl_->psos[i]->id, ser);
        }
        for (size_t i = 0u; i < impl_->dss.size(); ++i) {
            if (impl_->dss[i] && BS_DS_ID_IS_VALID(impl_->dss[i]->id))
                deps_.pso_svc->vt->destroy_ds(deps_.pso_svc->shader, impl_->dss[i]->id, ser);
        }
    }
    if (deps_.res_svc && deps_.res_svc->vt) {
        for (size_t i = 0u; i < impl_->smps.size(); ++i) {
            if (impl_->smps[i] && BS_SMP_ID_IS_VALID(impl_->smps[i]->id))
                deps_.res_svc->vt->destroy_smp(deps_.res_svc->res, impl_->smps[i]->id, ser);
        }
        if (BS_TEX_ID_IS_VALID(impl_->white_tex_2d)) {
            deps_.res_svc->vt->destroy_tex(deps_.res_svc->res, impl_->white_tex_2d, ser);
            impl_->white_tex_2d = bs_tex_id{};
        }
    }
    if (impl_->tongs_stream && impl_->bind_vt.stream_destroy) {
        impl_->bind_vt.stream_destroy(impl_->tongs_stream);
        impl_->tongs_stream = nullptr;
    }
    if (impl_->tongs && impl_->bind_vt.destroy) {
        impl_->bind_vt.destroy(impl_->tongs, ser);
        impl_->tongs = nullptr;
    }
}

uint64_t DrawEngine::Impl::retire_serial(const DrawDeps &d) const noexcept {
    if (d.sync_svc && d.sync_svc->vt && d.sync_svc->vt->submitted_serial) {
        return d.sync_svc->vt->submitted_serial(d.sync_svc->sync);
    }
    return 0ull;
}

bool DrawEngine::Impl::ensure_gpu_init(const DrawDeps &d) noexcept {
    if (gpu_ready) return true;
    if (!d.forge_svc || !d.res_svc || !d.res_svc->vt) return false;
    if (bs_forge_binding_resolve_v1(&bind_vt) != 0) return false;
    bs_tongs_cfg_t cfg{};
    cfg.static_reserve_bytes = 256u;
    cfg.static_total_bytes = 64u * 1024u;
    cfg.ring_bytes_per_frame = kTongsFrameBytes;
    cfg.ring_frame_count = 3u;
    tongs = bs_forge_binding_create_tongs_v1(d.forge_svc, &cfg);
    if (!tongs || bind_vt.init_gpu(tongs) != 0) return false;
    tongs_stream = bind_vt.stream_create(tongs);
    if (!tongs_stream) return false;
    bind_vt.stream_begin(tongs_stream, frame_counter++, 0u, 1u);
    bs_core_texture_desc_t td{};
    td.width = 1u;
    td.height = 1u;
    td.pixel_format = BS_CORE_FMT_RGBA8_UNORM;
    td.mip_levels = 1u;
    td.sample_count = 1u;
    td.usage_flags = 1u | 8u; /* Read | Shared */
    white_tex_2d = d.res_svc->vt->create_tex(d.res_svc->res, &td);
    if (BS_TEX_ID_IS_VALID(white_tex_2d) && d.res_svc->vt->update_tex) {
        uint32_t px = 0xFFFFFFFFu;
        bs_core_upload_tex_desc_t ud{};
        ud.width = 1u;
        ud.height = 1u;
        ud.bytes_per_row = 4u;
        d.res_svc->vt->update_tex(d.res_svc->res, white_tex_2d, &ud, &px, 4u);
    }
    gpu_ready = true;
    return true;
}

} // namespace d3d8
