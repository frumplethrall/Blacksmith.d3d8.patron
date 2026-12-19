/*
 * d3d8.patron/src/p_d3d8_core.c
 * Pure-C23 Direct3D 8 Patron Lifecycle, Forge Doorway Resolution & Capability Registration.
 *
 * Connects strictly to Blacksmith SDK doorways (Temper, Forge, Anvil, Core, Nibbler, Bellows)
 * with ZERO mutable globals, ZERO raw libc heap/OS primitives, and ZERO C++.
 */
#include "p_d3d8_internal.h"

#include <stddef.h>
#include <string.h>

#ifndef P_PATRON_VERSION_STR
#define P_PATRON_VERSION_STR "0.1.0.0"
#endif

static void d3d8_announce_active_patron(const bs_forge_window_service_v1_t *win_svc) {
    if (!win_svc) return;
    if (win_svc->size >= (uint32_t)(offsetof(bs_forge_window_service_v1_t, set_active_patron) +
                                    sizeof(win_svc->set_active_patron)) &&
        win_svc->set_active_patron) {
        win_svc->set_active_patron(win_svc->ctx, "d3d8", P_PATRON_VERSION_STR);
    } else if (win_svc->set_hud_tags) {
        win_svc->set_hud_tags(win_svc->ctx, "d3d8 " P_PATRON_VERSION_STR, nullptr);
    }
}

static const bs_forge_env_spec_t kD3d8EnvSpecs[6] = {
    { "BLACKSMITH_D3D8_MSAA",        BS_FORGE_ENV_BOOL, offsetof(p_d3d8_cfg_t, enable_msaa),          sizeof(int),      1u, 0u, nullptr },
    { "BLACKSMITH_D3D8_CURSOR_CAPS", BS_FORGE_ENV_BOOL, offsetof(p_d3d8_cfg_t, cursor_caps),          sizeof(int),      1u, 0u, nullptr },
    { "BLACKSMITH_D3D8_VSYNC",       BS_FORGE_ENV_BOOL, offsetof(p_d3d8_cfg_t, force_vsync),          sizeof(int),      0u, 0u, nullptr },
    { "MTLF_DISABLE_VSYNC",          BS_FORGE_ENV_BOOL, offsetof(p_d3d8_cfg_t, disable_vsync),        sizeof(int),      0u, 0u, nullptr },
    { "BLACKSMITH_D3D8_SHADER_LOG",  BS_FORGE_ENV_BOOL, offsetof(p_d3d8_cfg_t, shader_log),           sizeof(int),      0u, 0u, nullptr },
    { "BLACKSMITH_D3D8_MAX_TEX",     BS_FORGE_ENV_U32,  offsetof(p_d3d8_cfg_t, max_tex_dim_override), sizeof(uint32_t), 0u, 0u, nullptr },
};

static void d3d8_shader_log_cb(void *user_ctx, uint32_t level, const char *subsystem,
                               const char *category, const char *message) {
    p_d3d8_ctx_t *c = (p_d3d8_ctx_t *)user_ctx;
    if (!c || !c->nibbler) return;
    uint32_t nlvl = (level >= BS_CORE_LOG_ERROR) ? BS_NIB_LEVEL_ERROR : BS_NIB_LEVEL_WARN;
    bs_nibbler_fault(c->nibbler, P_D3D8_NIB_DOMAIN, nlvl,
                     category ? category : "shader_log",
                     subsystem ? subsystem : "core_shader",
                     level, message ? (uint32_t)strlen(message) : 0u,
                     BS_NIB_FMT_U32, "level", level);
}

void p_d3d8_host_display_metrics(const p_d3d8_ctx_t *ctx, uint32_t *out_w,
                                 uint32_t *out_h, uint32_t *out_hz) {
    uint32_t dw = 0u, dh = 0u, hz = 60u;
    if (ctx && ctx->win_svc && ctx->win_svc->get_display_metrics) {
        bs_display_metrics_t m;
        (void)bs_mem_zero(ctx->host_mem, &m, sizeof(m));
        ctx->win_svc->get_display_metrics(ctx->win_svc->ctx, &m);
        if (m.display_w > 0u && m.display_h > 0u) {
            dw = m.display_w;
            dh = m.display_h;
        } else if (m.window_w > 0u && m.window_h > 0u) {
            dw = m.window_w;
            dh = m.window_h;
        }
        if (m.refresh_hz > 0u) hz = m.refresh_hz;
    }
    if ((dw == 0u || dh == 0u) && ctx) {
        uint32_t hw = __atomic_load_n(&ctx->host_win_w, __ATOMIC_RELAXED);
        uint32_t hh = __atomic_load_n(&ctx->host_win_h, __ATOMIC_RELAXED);
        if (hw > 0u && hh > 0u) {
            dw = hw;
            dh = hh;
        }
    }
    if (dw == 0u || dh == 0u) {
        /* Headless fallback when no AppKit display/window metrics are attached */
        dw = 1280u;
        dh = 720u;
    }
    if (out_w)  *out_w  = dw;
    if (out_h)  *out_h  = dh;
    if (out_hz) *out_hz = hz;
}

uint32_t p_d3d8_alloc_anvil_slot(p_d3d8_ctx_t *ctx) {
    if (!ctx) return 0u;
    bs_lock_lock(&ctx->lock);
    uint32_t slot = 0u;
    if (ctx->anvil_slot_free_cnt > 0u) {
        slot = ctx->anvil_slot_free[--ctx->anvil_slot_free_cnt];
    } else if (ctx->next_anvil_slot < BS_ANVIL_MAX_SLOTS) {
        slot = ctx->next_anvil_slot++;
    }
    bs_lock_unlock(&ctx->lock);
    return slot;
}

void p_d3d8_free_anvil_slot(p_d3d8_ctx_t *ctx, uint32_t slot) {
    if (!ctx || slot == 0u || slot >= BS_ANVIL_MAX_SLOTS) return;
    bs_lock_lock(&ctx->lock);
    if (ctx->anvil_slot_free_cnt >= ctx->anvil_slot_free_cap) {
        uint32_t new_cap = ctx->anvil_slot_free_cap ? (ctx->anvil_slot_free_cap * 2u) : 64u;
        if (new_cap > BS_ANVIL_MAX_SLOTS) new_cap = BS_ANVIL_MAX_SLOTS;
        if (ctx->anvil_slot_free_cnt < new_cap) {
            uint32_t *nb = (uint32_t *)bs_mem_host_alloc(
                ctx->host_mem, (size_t)new_cap * sizeof(uint32_t), sizeof(uint32_t));
            if (nb) {
                if (ctx->anvil_slot_free_cnt > 0u && ctx->anvil_slot_free) {
                    (void)bs_mem_copy(ctx->host_mem, nb, (size_t)new_cap * sizeof(uint32_t),
                                      ctx->anvil_slot_free,
                                      (size_t)ctx->anvil_slot_free_cnt * sizeof(uint32_t));
                }
                bs_mem_host_free(ctx->host_mem, ctx->anvil_slot_free);
                ctx->anvil_slot_free     = nb;
                ctx->anvil_slot_free_cap = new_cap;
            }
        }
    }
    if (ctx->anvil_slot_free && ctx->anvil_slot_free_cnt < ctx->anvil_slot_free_cap) {
        ctx->anvil_slot_free[ctx->anvil_slot_free_cnt++] = slot;
    }
    bs_lock_unlock(&ctx->lock);
}

int p_d3d8_transient_tex_alloc(p_d3d8_ctx_t *ctx, const bs_core_texture_desc_t *td,
                               p_d3d8_transient_tex_t *out) {
    if (!ctx || !td || !out) return 0;
    (void)bs_mem_zero(ctx->host_mem, out, sizeof(*out));
    if (ctx->heap_pool_ready && ctx->anvil && ctx->frame.heap_pool_alloc_tex) {
        bs_tex_id            tid = { 0ull };
        bs_core_heap_alloc_t ha;
        (void)bs_mem_zero(ctx->host_mem, &ha, sizeof(ha));
        if (ctx->frame.heap_pool_alloc_tex(ctx->anvil, td, &tid, &ha) == BS_ANVIL_OK &&
            BS_TEX_ID_IS_VALID(tid)) {
            out->tex     = tid;
            out->alloc   = ha;
            out->width   = td->width;
            out->height  = td->height;
            out->mtl_fmt = td->pixel_format;
            out->on_heap = 1u;
            return 1;
        }
    }
    bs_tex_id tid = ctx->res_svc->vt->create_tex(ctx->res_svc->res, td);
    if (!BS_TEX_ID_IS_VALID(tid)) return 0;
    out->tex     = tid;
    out->width   = td->width;
    out->height  = td->height;
    out->mtl_fmt = td->pixel_format;
    out->on_heap = 0u;
    return 1;
}

void p_d3d8_transient_tex_release(p_d3d8_dev_t *dev, p_d3d8_transient_tex_t *t, int gpu_idle) {
    if (!dev || !dev->ctx || !t || !BS_TEX_ID_IS_VALID(t->tex)) return;
    p_d3d8_ctx_t *c = dev->ctx;
    if (t->on_heap && c->anvil && c->frame.heap_pool_release_tex) {
        if (!gpu_idle) {
            if (dev->enc_open) {
                (void)p_d3d8_submit_primary(dev, 1);
            } else if (dev->commit_seq > 0ull && c->sync_svc && c->sync_svc->vt) {
                (void)bs_forge_sync_wait_frame_done(c->sync_svc->sync, c->sync_svc->vt,
                                                    dev->commit_seq, 5000u);
            }
        }
        (void)c->frame.heap_pool_release_tex(c->anvil, t->tex, &t->alloc);
    } else {
        uint64_t ser = p_d3d8_retire_serial(c) + ((!gpu_idle && dev->enc_open) ? 1ull : 0ull);
        c->res_svc->vt->destroy_tex(c->res_svc->res, t->tex, ser);
    }
    (void)bs_mem_zero(c->host_mem, t, sizeof(*t));
}

uint64_t p_d3d8_retire_serial(const p_d3d8_ctx_t *ctx) {
    if (!ctx || !ctx->sync_svc || !ctx->sync_svc->vt || !ctx->sync_svc->vt->submitted_serial) {
        return 0ull;
    }
    return ctx->sync_svc->vt->submitted_serial(ctx->sync_svc->sync);
}

void p_d3d8_enc_ensure_open(p_d3d8_dev_t *dev) {
    if (!dev || !dev->ctx || dev->enc_open) return;
    p_d3d8_ctx_t *c = dev->ctx;
    if (c->frame.enc_begin && c->enc) {
        c->frame.enc_begin(c->enc);
        dev->enc_open = 1u;
    }
}

uint64_t p_d3d8_submit_primary(p_d3d8_dev_t *dev, int wait_done) {
    if (!dev || !dev->ctx) return 0ull;
    p_d3d8_ctx_t *c = dev->ctx;
    p_d3d8_draw_flush_pass(dev);
    if (!c->disp_svc || !c->disp_svc->vt || !c->disp_svc->vt->commit_encoders || !c->enc) {
        return 0ull;
    }
    if (dev->enc_open) {
        c->frame.enc_end(c->enc);
        dev->enc_open = 0u;
        uint64_t next_n = p_d3d8_retire_serial(c) + 1ull;
        struct bs_core_cmd_enc *encs[1] = { c->enc };
        c->disp_svc->vt->commit_encoders(c->disp_svc->display, encs, 1u, next_n);
        dev->commit_seq = next_n;
        if (dev->bind) p_d3d8_bind_on_commit(dev->bind, next_n);
    }
    if (wait_done && dev->commit_seq > 0ull && c->sync_svc && c->sync_svc->vt) {
        (void)bs_forge_sync_wait_frame_done(c->sync_svc->sync, c->sync_svc->vt,
                                            dev->commit_seq, 5000u);
    }
    return dev->commit_seq;
}

static int d3d8_dev_async_idle_pred(void *vdev) {
    const p_d3d8_dev_t *dev = (const p_d3d8_dev_t *)vdev;
    return __atomic_load_n(&dev->async_pending, __ATOMIC_ACQUIRE) == 0u;
}

int p_d3d8_submit_warmup_async(p_d3d8_dev_t *dev, const p_d3d8_pipe_warmup_t *desc) {
    if (!dev || !dev->ctx || !desc) return P_D3D8_ERR_INVALID;
    p_d3d8_ctx_t *c = dev->ctx;
    if (!c->svc.submit_async || c->svc.self_service_id == 0u) {
        return p_d3d8_svc_warmup_pipeline(dev, desc);
    }
    p_d3d8_warmup_job_t job;
    (void)bs_mem_zero(c->host_mem, &job, sizeof(job));
    job.dev  = dev;
    job.desc = *desc;
    (void)__atomic_fetch_add(&dev->async_pending, 1u, __ATOMIC_ACQ_REL);
    int rc = c->svc.submit_async(c->svc.host_ctx, c->svc.self_service_id,
                                 P_D3D8_JOB_WARMUP_PIPE, &job, (uint32_t)sizeof(job));
    if (rc != BS_FORGE_OK) {
        if (__atomic_sub_fetch(&dev->async_pending, 1u, __ATOMIC_ACQ_REL) == 0u) {
            bs_waitword_wake_all(&dev->async_ww);
        }
        return p_d3d8_svc_warmup_pipeline(dev, desc);
    }
    return P_D3D8_OK;
}

static uint64_t d3d8_bind_flush_wait_cb(void *cb_ctx) {
    return p_d3d8_submit_primary((p_d3d8_dev_t *)cb_ctx, 1);
}

static p_d3d8_dev_t *d3d8_svc_device_create(p_d3d8_ctx_t *ctx, const p_d3d8_present_params_t *pp) {
    if (!ctx || !pp) return nullptr;
    p_d3d8_present_params_t norm = *pp;
    if (norm.backbuffer_width == 0u || norm.backbuffer_height == 0u) {
        uint32_t dw = 0u, dh = 0u;
        p_d3d8_host_display_metrics(ctx, &dw, &dh, nullptr);
        if (norm.backbuffer_width == 0u)  norm.backbuffer_width  = dw;
        if (norm.backbuffer_height == 0u) norm.backbuffer_height = dh;
    }
    if (norm.backbuffer_format == P_D3D8_FMT_UNKNOWN) {
        norm.backbuffer_format = P_D3D8_FMT_X8R8G8B8;
    }
    uint32_t samples = (norm.multisample_type <= 1u) ? 1u : norm.multisample_type;
    if (samples > 1u && norm.swap_effect != P_D3D8_SWAPEFFECT_DISCARD) {
        bs_nibbler_fault(ctx->nibbler, P_D3D8_NIB_DOMAIN, BS_NIB_LEVEL_WARN,
                         "dev_create_msaa_swapeffect", __func__, samples, norm.swap_effect,
                         BS_NIB_FMT_U32, "bb_fmt", norm.backbuffer_format);
        return nullptr;
    }
    if (p_d3d8_svc_check_multisample(ctx, norm.backbuffer_format, samples) != P_D3D8_OK) {
        bs_nibbler_fault(ctx->nibbler, P_D3D8_NIB_DOMAIN, BS_NIB_LEVEL_WARN,
                         "dev_create_msaa_unsupported", __func__, samples, norm.backbuffer_format,
                         BS_NIB_FMT_U32, "w", norm.backbuffer_width);
        return nullptr;
    }
    if (norm.enable_auto_ds) {
        if (p_d3d8_svc_check_depth_stencil(ctx, P_D3D8_FMT_X8R8G8B8,
                                           norm.backbuffer_format,
                                           norm.auto_ds_format) != P_D3D8_OK ||
            p_d3d8_svc_check_multisample(ctx, norm.auto_ds_format, samples) != P_D3D8_OK) {
            bs_nibbler_fault(ctx->nibbler, P_D3D8_NIB_DOMAIN, BS_NIB_LEVEL_WARN,
                             "dev_create_ds_unsupported", __func__, norm.auto_ds_format, samples,
                             BS_NIB_FMT_U32, "bb_fmt", norm.backbuffer_format);
            return nullptr;
        }
    }

    p_d3d8_dev_t *dev = (p_d3d8_dev_t *)bs_mem_host_calloc(ctx->host_mem, 1u, sizeof(*dev));
    if (!dev) return nullptr;
    dev->ctx = ctx;
    dev->pp  = norm;
    dev->res = p_d3d8_res_mgr_create(dev);
    if (!dev->res) {
        bs_mem_host_free(ctx->host_mem, dev);
        return nullptr;
    }
    p_d3d8_bind_deps_t bdeps;
    (void)bs_mem_zero(ctx->host_mem, &bdeps, sizeof(bdeps));
    bdeps.tongs         = ctx->tongs;
    bdeps.tongs_vt      = &ctx->binding;
    bdeps.res_svc       = ctx->res_svc;
    bdeps.sync_svc      = ctx->sync_svc;
    bdeps.host_mem      = ctx->host_mem;
    bdeps.align_bytes   = ctx->temper_svc->profile->cache_line_bytes;
    bdeps.argbuf_slot   = P_D3D8_SLOT_DRAW_ARGBUF;
    bdeps.flush_wait_cb = d3d8_bind_flush_wait_cb;
    bdeps.cb_ctx        = dev;
    dev->bind           = p_d3d8_bind_create(&bdeps);
    if (!dev->bind) {
        p_d3d8_res_mgr_destroy(dev->res);
        bs_mem_host_free(ctx->host_mem, dev);
        return nullptr;
    }
    dev->pipes = p_d3d8_pipe_cache_create(dev);
    if (!dev->pipes) {
        p_d3d8_bind_destroy(dev->bind, p_d3d8_retire_serial(ctx));
        p_d3d8_res_mgr_destroy(dev->res);
        bs_mem_host_free(ctx->host_mem, dev);
        return nullptr;
    }
    dev->shaders = p_d3d8_shader_mgr_create(dev);
    if (!dev->shaders) {
        p_d3d8_pipe_cache_destroy(dev->pipes);
        p_d3d8_bind_destroy(dev->bind, p_d3d8_retire_serial(ctx));
        p_d3d8_res_mgr_destroy(dev->res);
        bs_mem_host_free(ctx->host_mem, dev);
        return nullptr;
    }

    p_d3d8_tex_desc_t bb_d;
    (void)bs_mem_zero(ctx->host_mem, &bb_d, sizeof(bb_d));
    bb_d.rtype        = P_D3D8_RTYPE_SURFACE;
    bb_d.width        = norm.backbuffer_width;
    bb_d.height       = norm.backbuffer_height;
    bb_d.depth        = 1u;
    bb_d.mip_levels   = 1u;
    bb_d.format       = norm.backbuffer_format;
    bb_d.usage        = P_D3D8_USAGE_RENDERTARGET;
    bb_d.pool         = P_D3D8_POOL_DEFAULT;
    bb_d.sample_count = samples;
    dev->bb_tex_handle = p_d3d8_svc_tex_create(dev, &bb_d);
    if (dev->bb_tex_handle == 0u) {
        p_d3d8_shader_mgr_destroy(dev->shaders);
        p_d3d8_pipe_cache_destroy(dev->pipes);
        p_d3d8_bind_destroy(dev->bind, p_d3d8_retire_serial(ctx));
        p_d3d8_res_mgr_destroy(dev->res);
        bs_mem_host_free(ctx->host_mem, dev);
        return nullptr;
    }

    if (norm.enable_auto_ds) {
        p_d3d8_tex_desc_t ds_d = bb_d;
        ds_d.format = norm.auto_ds_format;
        ds_d.usage  = P_D3D8_USAGE_DEPTHSTENCIL;
        dev->ds_tex_handle = p_d3d8_svc_tex_create(dev, &ds_d);
        if (dev->ds_tex_handle == 0u) {
            p_d3d8_shader_mgr_destroy(dev->shaders);
            p_d3d8_pipe_cache_destroy(dev->pipes);
            p_d3d8_bind_destroy(dev->bind, p_d3d8_retire_serial(ctx));
            p_d3d8_res_mgr_destroy(dev->res);
            bs_mem_host_free(ctx->host_mem, dev);
            return nullptr;
        }
    }

    dev->state = p_d3d8_state_create(dev);
    dev->tess  = dev->state ? p_d3d8_tess_create(dev) : nullptr;
    dev->draw  = dev->tess ? p_d3d8_draw_ctx_create(dev) : nullptr;
    if (!dev->state || !dev->tess || !dev->draw) {
        p_d3d8_draw_ctx_destroy(dev->draw);
        p_d3d8_tess_destroy(dev->tess);
        p_d3d8_state_destroy(dev->state);
        p_d3d8_shader_mgr_destroy(dev->shaders);
        p_d3d8_pipe_cache_destroy(dev->pipes);
        p_d3d8_bind_destroy(dev->bind, p_d3d8_retire_serial(ctx));
        p_d3d8_res_mgr_destroy(dev->res);
        bs_mem_host_free(ctx->host_mem, dev);
        return nullptr;
    }
    p_d3d8_state_reset_defaults(dev->state, dev->bb_tex_handle, dev->ds_tex_handle,
                                norm.backbuffer_width, norm.backbuffer_height,
                                norm.enable_auto_ds ? 1 : 0);

    if (ctx->disp_svc && ctx->disp_svc->vt && ctx->disp_svc->vt->resize_layer) {
        ctx->disp_svc->vt->resize_layer(ctx->disp_svc->display,
                                        norm.backbuffer_width, norm.backbuffer_height);
    }
    if (ctx->win_svc) {
        d3d8_announce_active_patron(ctx->win_svc);
        if (!norm.windowed && ctx->win_svc->has_window && ctx->win_svc->set_fullscreen &&
            ctx->win_svc->has_window(ctx->win_svc->ctx)) {
            ctx->win_svc->set_fullscreen(ctx->win_svc->ctx, 1u);
        }
    }

    bs_lock_lock(&ctx->lock);
    dev->next    = ctx->devices;
    ctx->devices = dev;
    bs_lock_unlock(&ctx->lock);

    bs_nibbler_add_counter(ctx->nibbler, P_D3D8_NIB_DOMAIN, "devices_created", 1ull);
    return dev;
}

static void d3d8_device_unlink_and_free(p_d3d8_ctx_t *ctx, p_d3d8_dev_t *dev) {
    bs_lock_lock(&ctx->lock);
    p_d3d8_dev_t **pp = &ctx->devices;
    while (*pp) {
        if (*pp == dev) {
            *pp = dev->next;
            break;
        }
        pp = &(*pp)->next;
    }
    bs_lock_unlock(&ctx->lock);
    bs_mem_host_free(ctx->host_mem, dev);
}

static void d3d8_svc_device_destroy(p_d3d8_dev_t *dev) {
    if (!dev || !dev->ctx) return;
    p_d3d8_ctx_t *ctx = dev->ctx;
    (void)bs_waitword_wait(&dev->async_ww, d3d8_dev_async_idle_pred, dev, 5000u);
    (void)p_d3d8_submit_primary(dev, 1);
    p_d3d8_draw_ctx_destroy(dev->draw);
    dev->draw          = nullptr;
    p_d3d8_tess_destroy(dev->tess);
    dev->tess          = nullptr;
    p_d3d8_state_destroy(dev->state);
    dev->state         = nullptr;
    p_d3d8_shader_mgr_destroy(dev->shaders);
    dev->shaders       = nullptr;
    p_d3d8_pipe_cache_destroy(dev->pipes);
    dev->pipes         = nullptr;
    p_d3d8_bind_destroy(dev->bind, p_d3d8_retire_serial(ctx));
    dev->bind          = nullptr;
    p_d3d8_res_mgr_destroy(dev->res);
    dev->res           = nullptr;
    dev->bb_tex_handle = 0u;
    dev->ds_tex_handle = 0u;
    d3d8_device_unlink_and_free(ctx, dev);
    bs_nibbler_add_counter(ctx->nibbler, P_D3D8_NIB_DOMAIN, "devices_destroyed", 1ull);
}

static uint32_t d3d8_svc_device_get_bb(const p_d3d8_dev_t *dev) {
    return dev ? dev->bb_tex_handle : 0u;
}

static uint32_t d3d8_svc_device_get_ds(const p_d3d8_dev_t *dev) {
    return dev ? dev->ds_tex_handle : 0u;
}

static int d3d8_validate_temper_scope(p_d3d8_ctx_t *c) {
    const bs_temper_profile_t *p = c->temper_svc->profile;
    if (!p || p->max_tex_dim_2d == 0u || p->max_tex_dim_3d == 0u || p->max_buffer_bytes == 0ull ||
        p->max_arg_buf_binds <= P_D3D8_SLOT_DRAW_ARGBUF || p->max_arg_tex_binds == 0u ||
        p->max_arg_smp_binds == 0u || p->max_vtx_buf_layouts == 0u ||
        p->arg_buf_tier < 2u || p->max_argbuf_samplers < P_D3D8_MAX_STAGES) {
        bs_nibbler_fault(c->nibbler, P_D3D8_NIB_DOMAIN, BS_NIB_LEVEL_ERROR,
                         "temper_scope_invalid", __func__,
                         p ? p->max_tex_dim_2d : 0u, p ? p->arg_buf_tier : 0u,
                         BS_NIB_FMT_U32, "max_arg_buf", p ? p->max_arg_buf_binds : 0u);
        return BS_FORGE_ERR_INVALID;
    }
    c->worker_budget = (c->temper_svc->vt && c->temper_svc->vt->recommend_workers)
                           ? c->temper_svc->vt->recommend_workers(c->temper_svc->temper, 0u)
                           : 1u;
    if (c->worker_budget == 0u) c->worker_budget = 1u;
    return BS_FORGE_OK;
}

static int d3d8_resolve_doorways(p_d3d8_ctx_t *c, const bs_forge_services_v1_t *svc) {
    c->res_svc    = bs_forge_lookup_resource_v1(svc);
    c->shader_svc = bs_forge_lookup_shader_v1(svc);
    c->pso_svc    = bs_forge_lookup_pso_v1(svc);
    c->frame_svc  = bs_forge_lookup_frame_v1(svc);
    c->sync_svc   = bs_forge_lookup_sync_v1(svc);
    c->disp_svc   = bs_forge_lookup_display_v1(svc);
    c->polish_svc = bs_forge_lookup_polish_v1(svc); /* optional "forge.polish.v1" */
    c->temper_svc = bs_forge_lookup_temper_v1(svc);
    c->win_svc    = bs_forge_lookup_window_v1(svc); /* optional in headless mode */
    c->nibbler    = bs_forge_lookup_nibbler_v1(svc);
    if (!c->res_svc || !c->shader_svc || !c->pso_svc || !c->frame_svc ||
        !c->sync_svc || !c->disp_svc || !c->temper_svc) {
        return BS_FORGE_ERR_NOENT;
    }
    if (!c->res_svc->vt || !c->frame_svc->vt || !c->sync_svc->vt ||
        !c->disp_svc->vt || !c->temper_svc->vt || !c->temper_svc->profile) {
        return BS_FORGE_ERR_INVALID;
    }
    if (bs_forge_frame_resolve_v1(&c->frame) != BS_FORGE_OK ||
        bs_forge_binding_resolve_v1(&c->binding) != BS_FORGE_OK ||
        bs_forge_shader_resolve_v1(&c->shader_vt) != BS_FORGE_OK) {
        return BS_FORGE_ERR_INVALID;
    }
    int rc = d3d8_validate_temper_scope(c);
    if (rc != BS_FORGE_OK) return rc;

    c->res_svc->vt->get_caps(c->res_svc->res, &c->core_caps);
    if (c->shader_vt.set_shader_log_cb && c->cfg.shader_log &&
        (c->core_caps.flags & BS_CORE_CAP_SHADER_LOG) != 0u) {
        (void)c->shader_vt.set_shader_log_cb(c->shader_svc->shader, d3d8_shader_log_cb,
                                             c, BS_CORE_LOG_INFO);
    }
    c->enc   = c->frame.enc_primary ? c->frame.enc_primary(c->frame_svc->cmd) : nullptr;
    c->anvil = bs_forge_frame_create_anvil_v1(svc, nullptr, nullptr);
    if (!c->enc || !c->anvil) return BS_FORGE_ERR_NOMEM;

    const bs_temper_profile_t *tp = c->temper_svc->profile;
    uint64_t ws = tp->recommended_working_set ? tp->recommended_working_set : tp->phys_mem_bytes;

    uint64_t ring_bytes = ws / 512ull;
    if (ring_bytes < (4ull << 20))  ring_bytes = (4ull << 20);
    if (ring_bytes > (16ull << 20)) ring_bytes = (16ull << 20);
    ring_bytes &= ~((1ull << 20) - 1ull);
    uint32_t static_total = 65536u;
    while (ring_bytes > (1ull << 20) &&
           (uint64_t)static_total + ring_bytes * 3ull > tp->max_buffer_bytes) {
        ring_bytes >>= 1u;
    }
    bs_tongs_cfg_t tcfg;
    (void)bs_mem_zero(c->host_mem, &tcfg, sizeof(tcfg));
    tcfg.static_reserve_bytes = 4096u;
    tcfg.static_total_bytes   = static_total;
    tcfg.ring_bytes_per_frame = (uint32_t)ring_bytes;
    tcfg.ring_frame_count     = 3u;
    c->tongs = bs_forge_binding_create_tongs_v1(svc, &tcfg);
    if (!c->tongs || !c->binding.init_gpu || c->binding.init_gpu(c->tongs) != BS_TONGS_OK) {
        return BS_FORGE_ERR_NOMEM;
    }

    if (c->frame.heap_pool_init) {
        uint64_t heap_bytes = ws / 128ull;
        if (heap_bytes < (32ull << 20)) heap_bytes = (32ull << 20);
        if (heap_bytes > (64ull << 20)) heap_bytes = (64ull << 20);
        heap_bytes &= ~((1ull << 20) - 1ull);
        if (c->frame.heap_pool_init(c->anvil, heap_bytes, BS_CORE_HEAP_STORAGE_PRIVATE) == BS_ANVIL_OK) {
            c->heap_pool_ready = 1u;
        }
    }
    return BS_FORGE_OK;
}

static void d3d8_cleanup_ctx(p_d3d8_ctx_t *c) {
    if (!c) return;
    __atomic_store_n(&c->shutting_down, 1u, __ATOMIC_RELEASE);
    p_d3d8_rpc_destroy(c->rpc);
    c->rpc = nullptr;
    while (c->devices) {
        d3d8_svc_device_destroy(c->devices);
    }
    if (c->tongs && c->binding.destroy) {
        c->binding.destroy(c->tongs, p_d3d8_retire_serial(c));
        c->tongs = nullptr;
    }
    if (c->anvil && c->frame.destroy) {
        c->frame.destroy(c->anvil, p_d3d8_retire_serial(c));
        c->anvil = nullptr;
    }
    bs_mem_t *hm = c->host_mem;
    bs_mem_host_free(hm, c->anvil_slot_free);
    c->anvil_slot_free     = nullptr;
    c->anvil_slot_free_cnt = 0u;
    c->anvil_slot_free_cap = 0u;
    bs_mem_host_free(hm, c);
    if (hm) bs_mem_host_ctx_destroy(hm);
}

static int p_d3d8_init(const bs_forge_services_v1_t *svc, void **out_ctx) {
    if (!svc || !out_ctx || svc->abi_version != BS_FORGE_ABI_VERSION) {
        return BS_FORGE_ERR_INVALID;
    }
    bs_mem_t *hm = bs_mem_host_ctx_create();
    p_d3d8_ctx_t *c = (p_d3d8_ctx_t *)bs_mem_host_calloc(hm, 1u, sizeof(*c));
    if (!c) {
        if (hm) bs_mem_host_ctx_destroy(hm);
        return BS_FORGE_ERR_NOMEM;
    }
    c->host_mem        = hm;
    c->svc             = *svc;
    c->lock            = (bs_lock_t)BS_LOCK_INIT;
    c->next_anvil_slot = 1u;

    bs_forge_env_load_table(&c->cfg, sizeof(c->cfg), kD3d8EnvSpecs,
                            (uint32_t)(sizeof(kD3d8EnvSpecs) / sizeof(kD3d8EnvSpecs[0])));

    int rc = d3d8_resolve_doorways(c, svc);
    if (rc != BS_FORGE_OK) {
        bs_nibbler_fault(c->nibbler, P_D3D8_NIB_DOMAIN, BS_NIB_LEVEL_ERROR,
                         "doorway_resolve_failed", __func__, 0u, 0u,
                         BS_NIB_FMT_I32, "rc", (uint32_t)rc);
        d3d8_cleanup_ctx(c);
        return rc;
    }

    c->pub_svc.size                     = (uint32_t)sizeof(c->pub_svc);
    c->pub_svc.abi_version              = P_D3D8_ABI_V1;
    c->pub_svc.ctx                      = c;
    c->pub_svc.get_caps                 = p_d3d8_svc_get_caps;
    c->pub_svc.get_adapter_id           = p_d3d8_svc_get_adapter_id;
    c->pub_svc.enum_modes               = p_d3d8_svc_enum_modes;
    c->pub_svc.get_display_mode         = p_d3d8_svc_get_display_mode;
    c->pub_svc.check_device_type        = p_d3d8_svc_check_device_type;
    c->pub_svc.check_device_format      = p_d3d8_svc_check_device_format;
    c->pub_svc.check_depth_stencil      = p_d3d8_svc_check_depth_stencil;
    c->pub_svc.check_multisample        = p_d3d8_svc_check_multisample;
    c->pub_svc.device_create            = d3d8_svc_device_create;
    c->pub_svc.device_destroy           = d3d8_svc_device_destroy;
    c->pub_svc.device_get_backbuffer    = d3d8_svc_device_get_bb;
    c->pub_svc.device_get_depth_stencil = d3d8_svc_device_get_ds;
    c->pub_svc.buf_create               = p_d3d8_svc_buf_create;
    c->pub_svc.buf_lock                 = p_d3d8_svc_buf_lock;
    c->pub_svc.buf_unlock               = p_d3d8_svc_buf_unlock;
    c->pub_svc.buf_readback             = p_d3d8_svc_buf_readback;
    c->pub_svc.buf_destroy              = p_d3d8_svc_buf_destroy;
    c->pub_svc.tex_create               = p_d3d8_svc_tex_create;
    c->pub_svc.tex_upload               = p_d3d8_svc_tex_upload;
    c->pub_svc.tex_copy                 = p_d3d8_svc_tex_copy;
    c->pub_svc.tex_readback             = p_d3d8_svc_tex_readback;
    c->pub_svc.tex_destroy              = p_d3d8_svc_tex_destroy;
    c->pub_svc.palette_set              = p_d3d8_svc_palette_set;
    c->pub_svc.palette_get              = p_d3d8_svc_palette_get;
    c->pub_svc.palette_set_current      = p_d3d8_svc_palette_set_current;
    c->pub_svc.palette_get_current      = p_d3d8_svc_palette_get_current;
    c->pub_svc.vs_create                = p_d3d8_svc_vs_create;
    c->pub_svc.vs_destroy               = p_d3d8_svc_vs_destroy;
    c->pub_svc.ps_create                = p_d3d8_svc_ps_create;
    c->pub_svc.ps_destroy               = p_d3d8_svc_ps_destroy;
    c->pub_svc.get_pipe_stats           = p_d3d8_svc_get_pipe_stats;
    c->pub_svc.warmup_pipeline          = p_d3d8_svc_warmup_pipeline;
    c->pub_svc.begin_scene              = p_d3d8_svc_begin_scene;
    c->pub_svc.end_scene                = p_d3d8_svc_end_scene;
    c->pub_svc.reset                    = p_d3d8_svc_reset;
    c->pub_svc.set_render_target        = p_d3d8_svc_set_render_target;
    c->pub_svc.get_render_target        = p_d3d8_svc_get_render_target;
    c->pub_svc.set_viewport             = p_d3d8_svc_set_viewport;
    c->pub_svc.get_viewport             = p_d3d8_svc_get_viewport;
    c->pub_svc.set_render_state         = p_d3d8_svc_set_render_state;
    c->pub_svc.get_render_state         = p_d3d8_svc_get_render_state;
    c->pub_svc.set_tss                  = p_d3d8_svc_set_tss;
    c->pub_svc.get_tss                  = p_d3d8_svc_get_tss;
    c->pub_svc.set_transform            = p_d3d8_svc_set_transform;
    c->pub_svc.get_transform            = p_d3d8_svc_get_transform;
    c->pub_svc.multiply_transform       = p_d3d8_svc_multiply_transform;
    c->pub_svc.set_material             = p_d3d8_svc_set_material;
    c->pub_svc.get_material             = p_d3d8_svc_get_material;
    c->pub_svc.set_light                = p_d3d8_svc_set_light;
    c->pub_svc.get_light                = p_d3d8_svc_get_light;
    c->pub_svc.light_enable             = p_d3d8_svc_light_enable;
    c->pub_svc.get_light_enable         = p_d3d8_svc_get_light_enable;
    c->pub_svc.set_clip_plane           = p_d3d8_svc_set_clip_plane;
    c->pub_svc.get_clip_plane           = p_d3d8_svc_get_clip_plane;
    c->pub_svc.set_clip_status          = p_d3d8_svc_set_clip_status;
    c->pub_svc.get_clip_status          = p_d3d8_svc_get_clip_status;
    c->pub_svc.set_texture              = p_d3d8_svc_set_texture;
    c->pub_svc.set_stream_source        = p_d3d8_svc_set_stream_source;
    c->pub_svc.set_indices              = p_d3d8_svc_set_indices;
    c->pub_svc.set_vertex_shader        = p_d3d8_svc_set_vertex_shader;
    c->pub_svc.set_vs_const             = p_d3d8_svc_set_vs_const;
    c->pub_svc.get_vs_const             = p_d3d8_svc_get_vs_const;
    c->pub_svc.set_pixel_shader         = p_d3d8_svc_set_pixel_shader;
    c->pub_svc.set_ps_const             = p_d3d8_svc_set_ps_const;
    c->pub_svc.get_ps_const             = p_d3d8_svc_get_ps_const;
    c->pub_svc.set_gamma_ramp           = p_d3d8_svc_set_gamma_ramp;
    c->pub_svc.get_gamma_ramp           = p_d3d8_svc_get_gamma_ramp;
    c->pub_svc.sb_begin                 = p_d3d8_svc_sb_begin;
    c->pub_svc.sb_end                   = p_d3d8_svc_sb_end;
    c->pub_svc.sb_create                = p_d3d8_svc_sb_create;
    c->pub_svc.sb_apply                 = p_d3d8_svc_sb_apply;
    c->pub_svc.sb_capture               = p_d3d8_svc_sb_capture;
    c->pub_svc.sb_delete                = p_d3d8_svc_sb_delete;
    c->pub_svc.clear                    = p_d3d8_svc_clear;
    c->pub_svc.draw_prim                = p_d3d8_svc_draw_prim;
    c->pub_svc.draw_indexed_prim        = p_d3d8_svc_draw_indexed_prim;
    c->pub_svc.draw_prim_up             = p_d3d8_svc_draw_prim_up;
    c->pub_svc.draw_indexed_prim_up     = p_d3d8_svc_draw_indexed_prim_up;
    c->pub_svc.draw_rect_patch          = p_d3d8_svc_draw_rect_patch;
    c->pub_svc.draw_tri_patch           = p_d3d8_svc_draw_tri_patch;
    c->pub_svc.delete_patch             = p_d3d8_svc_delete_patch;
    c->pub_svc.process_vertices         = p_d3d8_svc_process_vertices;
    c->pub_svc.present                  = p_d3d8_svc_present;

    c->rpc = p_d3d8_rpc_create(c);
    if (!c->rpc) {
        d3d8_cleanup_ctx(c);
        return BS_FORGE_ERR_NOMEM;
    }

    if (svc->register_capability) {
        bs_cap_desc_v1_t cap;
        (void)bs_mem_zero(c->host_mem, &cap, sizeof(cap));
        cap.size          = (uint32_t)sizeof(cap);
        cap.domain        = BS_CAP_DOMAIN_DRIVER;
        cap.cap_name      = P_D3D8_CAP_DRIVER;
        cap.provider_name = "d3d8.8.1.0";
        cap.impl_version  = BS_CAP_VERSION(8u, 1u, 0u);
        cap.priority      = BS_CAP_PRIO_DROPIN;
        cap.abi_version   = P_D3D8_ABI_V1;
        cap.service_ptr   = &c->pub_svc;
        rc = svc->register_capability(svc->host_ctx, svc->self_service_id, &cap);
        if (rc != BS_FORGE_OK) {
            d3d8_cleanup_ctx(c);
            return rc;
        }

        bs_cap_desc_v1_t rpc_cap;
        (void)bs_mem_zero(c->host_mem, &rpc_cap, sizeof(rpc_cap));
        rpc_cap.size          = (uint32_t)sizeof(rpc_cap);
        rpc_cap.domain        = BS_CAP_DOMAIN_DRIVER;
        rpc_cap.cap_name      = P_D3D8_CAP_GUEST_RPC;
        rpc_cap.provider_name = "d3d8.rpc.8.1.0";
        rpc_cap.impl_version  = BS_CAP_VERSION(8u, 1u, 0u);
        rpc_cap.priority      = BS_CAP_PRIO_DROPIN;
        rpc_cap.abi_version   = BS_GUEST_RPC_ABI_V1;
        rpc_cap.service_ptr   = (void *)p_d3d8_rpc_get_service(c->rpc);
        rc = svc->register_capability(svc->host_ctx, svc->self_service_id, &rpc_cap);
        if (rc != BS_FORGE_OK) {
            d3d8_cleanup_ctx(c);
            return rc;
        }
    }
    d3d8_announce_active_patron(c->win_svc);

    bs_nibbler_add_counter(c->nibbler, P_D3D8_NIB_DOMAIN, "patron_init", 1ull);
    *out_ctx = c;
    return BS_FORGE_OK;
}

static void p_d3d8_shutdown(void *ctx) {
    p_d3d8_ctx_t *c = (p_d3d8_ctx_t *)ctx;
    if (!c) return;
    if (c->sync_svc && c->sync_svc->vt && c->sync_svc->vt->wait_idle) {
        (void)c->sync_svc->vt->wait_idle(c->sync_svc->sync, 5000u);
    }
    d3d8_cleanup_ctx(c);
}

static int p_d3d8_on_event(void *ctx, uint32_t kind, const void *body, uint32_t len) {
    p_d3d8_ctx_t *c = (p_d3d8_ctx_t *)ctx;
    if (!c) return BS_FORGE_OK;

    if (kind == BS_FORGE_EVENT_WINDOW && body && len >= (uint32_t)sizeof(bs_window_event_t)) {
        const bs_window_event_t *we = (const bs_window_event_t *)body;
        if (we->event_type == BS_WINDOW_EVENT_RESIZE && we->w > 0u && we->h > 0u) {
            __atomic_store_n(&c->host_win_w, we->w, __ATOMIC_RELAXED);
            __atomic_store_n(&c->host_win_h, we->h, __ATOMIC_RELAXED);
            if (c->disp_svc && c->disp_svc->vt && c->disp_svc->vt->resize_layer) {
                c->disp_svc->vt->resize_layer(c->disp_svc->display, we->w, we->h);
            }
            bs_nibbler_add_counter(c->nibbler, P_D3D8_NIB_DOMAIN, "window_resizes", 1ull);
        } else if (we->event_type == BS_WINDOW_EVENT_FOCUS) {
            __atomic_store_n(&c->host_focused, we->flags ? 1u : 0u, __ATOMIC_RELAXED);
        } else if (we->event_type == BS_WINDOW_EVENT_CLOSE) {
            __atomic_store_n(&c->shutting_down, 1u, __ATOMIC_RELEASE);
        }
    } else if (kind == BS_FORGE_EVENT_HOTKEY && body && len >= (uint32_t)sizeof(uint32_t)) {
        uint32_t hk = 0u;
        (void)bs_mem_copy(c->host_mem, &hk, sizeof(hk), body, sizeof(hk));
        if (hk == BS_WINDOW_HOTKEY_FRAME_CAPTURE) {
            __atomic_store_n(&c->capture_armed, 1u, __ATOMIC_RELEASE);
            bs_nibbler_add_counter(c->nibbler, P_D3D8_NIB_DOMAIN, "hotkey_capture", 1ull);
        }
    } else if (kind == BS_FORGE_EVENT_GPU_FAULT) {
        uint32_t code = 0u;
        if (body && len >= (uint32_t)sizeof(uint32_t)) {
            (void)bs_mem_copy(c->host_mem, &code, sizeof(code), body, sizeof(code));
        }
        bs_nibbler_fault(c->nibbler, P_D3D8_NIB_DOMAIN, BS_NIB_LEVEL_ERROR,
                         "gpu_fault_event", __func__, code, len,
                         BS_NIB_FMT_U32, "fault_code", code);
    } else if (kind == BS_FORGE_EVENT_SHUTDOWN) {
        __atomic_store_n(&c->shutting_down, 1u, __ATOMIC_RELEASE);
    }
    return BS_FORGE_OK;
}

static int p_d3d8_on_async_job(void *ctx, uint32_t job_kind, const void *data, uint32_t len) {
    p_d3d8_ctx_t *c = (p_d3d8_ctx_t *)ctx;
    if (!c || !data) return BS_FORGE_ERR_INVALID;
    if (job_kind == P_D3D8_JOB_WARMUP_PIPE && len >= (uint32_t)sizeof(p_d3d8_warmup_job_t)) {
        p_d3d8_warmup_job_t job;
        (void)bs_mem_copy(c->host_mem, &job, sizeof(job), data, sizeof(job));
        if (job.dev) {
            if (!__atomic_load_n(&c->shutting_down, __ATOMIC_ACQUIRE)) {
                (void)p_d3d8_svc_warmup_pipeline(job.dev, &job.desc);
            }
            if (__atomic_sub_fetch(&job.dev->async_pending, 1u, __ATOMIC_ACQ_REL) == 0u) {
                bs_waitword_wake_all(&job.dev->async_ww);
            }
        }
        return BS_FORGE_OK;
    }
    return BS_FORGE_ERR_INVALID;
}

static void *p_d3d8_query_service(void *ctx, const char *service_name) {
    p_d3d8_ctx_t *c = (p_d3d8_ctx_t *)ctx;
    if (!c || !service_name) return nullptr;
    if (strcmp(service_name, P_D3D8_SERVICE_NAME) == 0) return &c->pub_svc;
    return nullptr;
}

static const bs_forge_services_contract_v1_t kD3d8Contract = {
    .size           = (uint32_t)sizeof(bs_forge_services_contract_v1_t),
    .abi_version    = BS_FORGE_ABI_VERSION,
    .service_id     = 0u, /* dynamic ID assigned by Forge */
    .name           = P_D3D8_SERVICE_NAME,
    .init           = p_d3d8_init,
    .shutdown       = p_d3d8_shutdown,
    .on_event       = p_d3d8_on_event,
    .on_async_job   = p_d3d8_on_async_job,
    .query_service  = p_d3d8_query_service,
    .event_priority = BS_FORGE_PRIO_NORMAL,
    .display_name   = "Blacksmith Direct3D 8 Patron",
};

const bs_forge_services_contract_v1_t *p_d3d8_get_contract_v1(void) {
    return &kD3d8Contract;
}
