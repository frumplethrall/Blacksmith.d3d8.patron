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
    : deps_(deps), lock_(BS_LOCK_INIT), impl_(bs_mem::make_unique<DrawImpl>()) {}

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

uint64_t DrawImpl::retire_serial(const DrawDeps &d) const noexcept {
    if (d.sync_svc && d.sync_svc->vt && d.sync_svc->vt->submitted_serial) {
        return d.sync_svc->vt->submitted_serial(d.sync_svc->sync);
    }
    return 0ull;
}

bool DrawImpl::ensure_gpu_init(const DrawDeps &d) noexcept {
    if (gpu_ready) return true;
    if (!d.forge_svc.lookup_service || !d.res_svc || !d.res_svc->vt) return false;
    if (bs_forge_binding_resolve_v1(&bind_vt) != 0) return false;
    bs_tongs_cfg_t cfg{};
    cfg.static_reserve_bytes = 256u;
    cfg.static_total_bytes = 64u * 1024u;
    cfg.ring_bytes_per_frame = kTongsFrameBytes;
    cfg.ring_frame_count = 4u;
    tongs = bs_forge_binding_create_tongs_v1(&d.forge_svc, &cfg);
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

namespace {

void copy_entry_name(char dst[48], const char *src) noexcept {
    uint32_t i = 0u;
    if (src) {
        for (; i < 47u && src[i] != '\0'; ++i) dst[i] = src[i];
    }
    for (; i < 48u; ++i) dst[i] = '\0';
}

bool pso_key_eq(const PsoKey &a, const PsoKey &b) noexcept {
    return a.vs_lib_raw == b.vs_lib_raw && a.fs_lib_raw == b.fs_lib_raw &&
           a.color_fmt == b.color_fmt && a.depth_fmt == b.depth_fmt &&
           a.sample_count == b.sample_count && a.blend_enable == b.blend_enable &&
           a.blend_factors == b.blend_factors && a.write_mask == b.write_mask &&
           a.pso_flags == b.pso_flags;
}

bool ds_desc_eq(const bs_core_ds_stencil_desc_t &a, const bs_core_ds_stencil_desc_t &b) noexcept {
    return a.depth_compare_func == b.depth_compare_func &&
           a.depth_write_enable == b.depth_write_enable &&
           a.stencil_enable == b.stencil_enable &&
           a.front.fail_op == b.front.fail_op &&
           a.front.depth_fail_op == b.front.depth_fail_op &&
           a.front.pass_op == b.front.pass_op &&
           a.front.compare_func == b.front.compare_func &&
           a.front.read_mask == b.front.read_mask &&
           a.front.write_mask == b.front.write_mask;
}

} // namespace

bool DrawImpl::tongs_upload(const DrawDeps &d, const void *src, uint32_t bytes,
                                    bs_buf_id &out_buf, uint32_t &out_off) noexcept {
    if (!ensure_gpu_init(d) || !src || bytes == 0u || !d.res_svc || !d.res_svc->vt->update_buf)
        return false;
    uint32_t aligned = (bytes + 15u) & ~15u;
    uint32_t off = 0u, ridx = 0u, epoch = 0u;
    if (bind_vt.stream_alloc(tongs_stream, aligned, &off, &ridx, &epoch) != 0) return false;
    bs_buf_id hb = bind_vt.heap_buf(tongs);
    if (!BS_BUF_ID_IS_VALID(hb)) return false;
    if (d.res_svc->vt->update_buf(d.res_svc->res, hb, off, src, bytes) != 0) return false;
    out_buf = hb;
    out_off = off;
    return true;
}

bs_pso_id DrawImpl::get_pso(const DrawDeps &d, const PsoKey &k,
                                    const char *vs_e, const char *fs_e) noexcept {
    for (size_t i = 0u; i < psos.size(); ++i) {
        if (psos[i] && pso_key_eq(psos[i]->key, k)) return psos[i]->id;
    }
    if (!d.pso_svc || !d.pso_svc->vt || !d.pso_svc->vt->submit_pso) return bs_pso_id{};
    bs_core_pso_desc_t desc{};
    bs_mem::zero_obj(desc);
    desc.color_format = k.color_fmt;
    desc.depth_format = k.depth_fmt;
    desc.sample_count = k.sample_count > 0u ? k.sample_count : 1u;
    desc.blend_enable = k.blend_enable;
    desc.blend_factors = k.blend_factors;
    desc.color_write_mask = k.write_mask;
    desc.pso_flags = k.pso_flags;
    copy_entry_name(desc.vs_entry, vs_e);
    copy_entry_name(desc.fs_entry, fs_e);
    bs_lib_id vl{k.vs_lib_raw};
    bs_lib_id fl{k.fs_lib_raw};
    bs_pso_id pid = d.pso_svc->vt->submit_pso(d.pso_svc->shader, &desc, vl, fl,
                                              nullptr, 0u, nullptr, 0u);
    if (BS_PSO_ID_IS_VALID(pid) && d.pso_svc->vt->flush_compiles) {
        d.pso_svc->vt->flush_compiles(d.pso_svc->shader);
    }
    if (!BS_PSO_ID_IS_VALID(pid)) return bs_pso_id{};
    auto ent = bs_mem::make_unique<PsoEntry>();
    if (ent) {
        ent->key = k;
        ent->id = pid;
        psos.push_back(std::move(ent));
    }
    return pid;
}

bs_ds_id DrawImpl::get_ds(const DrawDeps &d, const bs_core_ds_stencil_desc_t &desc) noexcept {
    for (size_t i = 0u; i < dss.size(); ++i) {
        if (dss[i] && ds_desc_eq(dss[i]->desc, desc)) return dss[i]->id;
    }
    if (!d.pso_svc || !d.pso_svc->vt || !d.pso_svc->vt->create_ds) return bs_ds_id{};
    bs_ds_id dsid = d.pso_svc->vt->create_ds(d.pso_svc->shader, &desc);
    if (!BS_DS_ID_IS_VALID(dsid)) return bs_ds_id{};
    auto ent = bs_mem::make_unique<DsEntry>();
    if (ent) {
        bs_mem::copy_obj(ent->desc, desc);
        ent->id = dsid;
        dss.push_back(std::move(ent));
    }
    return dsid;
}

bs_smp_id DrawImpl::get_smp(const DrawDeps &d, const bs_core_sampler_desc_t &desc) noexcept {
    uint32_t bb = __builtin_bit_cast(uint32_t, desc.lod_bias);
    uint32_t mn = __builtin_bit_cast(uint32_t, desc.lod_min);
    uint32_t mx = __builtin_bit_cast(uint32_t, desc.lod_max);
    for (size_t i = 0u; i < smps.size(); ++i) {
        const SmpEntry *s = smps[i].get();
        if (s && s->min_mag == desc.min_mag_linear && s->addr == desc.addr_clamp &&
            s->bias_bits == bb && s->min_bits == mn && s->max_bits == mx) {
            return s->id;
        }
    }
    if (!d.res_svc || !d.res_svc->vt || !d.res_svc->vt->create_smp) return bs_smp_id{};
    bs_smp_id sid = d.res_svc->vt->create_smp(d.res_svc->res, &desc);
    if (!BS_SMP_ID_IS_VALID(sid)) return bs_smp_id{};
    auto ent = bs_mem::make_unique<SmpEntry>();
    if (ent) {
        ent->min_mag = desc.min_mag_linear;
        ent->addr = desc.addr_clamp;
        ent->bias_bits = bb;
        ent->min_bits = mn;
        ent->max_bits = mx;
        ent->id = sid;
        smps.push_back(std::move(ent));
    }
    return sid;
}

DevDrawCtx *DrawImpl::find_or_create_dev(const DrawDeps &d, uint32_t dev_h) noexcept {
    for (size_t i = 0u; i < devs.size(); ++i) {
        if (devs[i] && devs[i]->dev_h == dev_h) return devs[i].get();
    }
    if (!d.devs || !d.devs->has_device(dev_h)) return nullptr;
    auto ctx = bs_mem::make_unique<DevDrawCtx>();
    if (!ctx) return nullptr;
    ctx->dev_h = dev_h;
    DevDrawCtx *ptr = ctx.get();
    devs.push_back(std::move(ctx));
    return ptr;
}

bool DrawImpl::resolve_targets(const DrawDeps &d, uint32_t dev_h,
                                       PassTargets &out) noexcept {
    bs_mem::zero_obj(out);
    if (!d.devs) return false;
    bs_tex_id imp_bb{}, imp_ds{};
    p_d3d8_wire_pp_t pp{};
    if (!d.devs->get_implicit_targets(dev_h, imp_bb, imp_ds, pp)) return false;
    uint32_t rt_h = 0u, ds_h = 0u;
    d.devs->get_active_targets(dev_h, rt_h, ds_h);
    const FormatDesc *bbf = find_format(pp.bb_format);
    const FormatDesc *dsf = pp.auto_ds ? find_format(pp.auto_ds_fmt) : nullptr;
    out.color_tex = imp_bb;
    out.color_fmt = bbf ? bbf->mtl_fmt : BS_CORE_FMT_BGRA8_UNORM;
    out.width = pp.bb_width;
    out.height = pp.bb_height;
    if (rt_h >= 1000u && d.res) {
        TexInfo ti{};
        if (d.res->get_tex_info(dev_h, rt_h, ti) && BS_TEX_ID_IS_VALID(ti.id)) {
            out.color_tex = ti.id;
            out.color_fmt = ti.mtl_fmt;
            out.width = ti.width;
            out.height = ti.height;
        }
    }
    if (ds_h >= 1000u && d.res) {
        TexInfo ti{};
        if (d.res->get_tex_info(dev_h, ds_h, ti) && BS_TEX_ID_IS_VALID(ti.id)) {
            out.depth_tex = ti.id;
            out.depth_fmt = ti.mtl_fmt;
        }
    } else if (ds_h != 0u && BS_TEX_ID_IS_VALID(imp_ds)) {
        out.depth_tex = imp_ds;
        out.depth_fmt = dsf ? dsf->mtl_fmt : BS_CORE_FMT_D32_FLOAT;
    }
    return BS_TEX_ID_IS_VALID(out.color_tex) && out.width > 0u && out.height > 0u;
}

int DrawEngine::readback_rt(const p_d3d8_wire_readback_req_t &req) noexcept {
    if (req.dst_ptr == 0ull || req.byte_size == 0u) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    DevDrawCtx *ctx = impl_ ? impl_->find_or_create_dev(deps_, req.dev_h) : nullptr;
    if (!ctx || !deps_.frame_svc || !deps_.frame_svc->vt || !deps_.frame_svc->vt->readback_texture)
        return P_D3D8_ERR_INVALID;
    impl_->flush_dev_locked(deps_, *ctx);
    if (deps_.sync_svc && deps_.sync_svc->vt && deps_.sync_svc->vt->wait_idle) {
        deps_.sync_svc->vt->wait_idle(deps_.sync_svc->sync, 2000u);
    }
    bs_tex_id src_tex{};
    uint32_t tw = 0u, th = 0u;
    if (req.flags >= 1000u) {
        TexInfo ti{};
        if (!deps_.res || !deps_.res->get_tex_info(req.dev_h, req.flags, ti) || !BS_TEX_ID_IS_VALID(ti.id)) {
            return P_D3D8_ERR_INVALID;
        }
        src_tex = ti.id;
        tw = ti.width;
        th = ti.height;
    } else if (req.flags > 0u) {
        bs_tex_id ds{};
        p_d3d8_wire_pp_t pp{};
        if (!deps_.devs || !deps_.devs->get_implicit_targets(req.dev_h, src_tex, ds, pp) ||
            !BS_TEX_ID_IS_VALID(src_tex)) {
            return P_D3D8_ERR_INVALID;
        }
        tw = pp.bb_width;
        th = pp.bb_height;
    } else {
        PassTargets t{};
        if (!impl_->resolve_targets(deps_, req.dev_h, t)) return P_D3D8_ERR_INVALID;
        src_tex = t.color_tex;
        tw = t.width;
        th = t.height;
    }
    uint32_t w = (req.width > 0u && req.width <= tw) ? req.width : tw;
    uint32_t h = (req.height > 0u && req.height <= th) ? req.height : th;
    uint32_t pitch = req.row_pitch > 0u ? req.row_pitch : (w * 4u);
    void *dst = reinterpret_cast<void *>(static_cast<uintptr_t>(req.dst_ptr));
    int rc = deps_.frame_svc->vt->readback_texture(deps_.frame_svc->cmd, src_tex,
                                                   0u, 0u, 0u, w, h, pitch, dst, req.byte_size);
    return (rc == 0) ? P_D3D8_OK : P_D3D8_ERR_INVALID;
}

} // namespace d3d8
