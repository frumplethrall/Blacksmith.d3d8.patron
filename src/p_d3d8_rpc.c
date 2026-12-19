/*
 * d3d8.patron/src/p_d3d8_rpc.c
 * Pure-C23 Host Guest RPC Bridge ("guest.rpc.d3d8") wired onto bs-patron-winegen.
 *
 * Maps 32-bit guest device handles (gen<<16 | slot) safely onto p_d3d8_service_v1_t
 * with zero mutable globals, zero raw libc heap/mem/OS, and strict boundary validation.
 */
#include "p_d3d8_internal.h"
#include "d3d8_wine_host.h"

#include <stddef.h>
#include <stdint.h>

#define P_D3D8_RPC_MAX_DEVS 64u

typedef struct p_d3d8_rpc_dev_slot {
    p_d3d8_dev_t *dev;
    uint16_t      gen;
    uint16_t      in_use;
} p_d3d8_rpc_dev_slot_t;

struct p_d3d8_rpc {
    p_d3d8_ctx_t          *ctx;
    bs_lock_t              lock;
    p_d3d8_rpc_dev_slot_t  slots[P_D3D8_RPC_MAX_DEVS];
    p_d3d8_wine_rpc_t      wine_rpc;
};

static uint32_t rpc_reg_dev(p_d3d8_rpc_t *r, p_d3d8_dev_t *dev) {
    if (!r || !dev) return 0u;
    bs_lock_lock(&r->lock);
    for (uint32_t i = 0u; i < P_D3D8_RPC_MAX_DEVS; i++) {
        if (!r->slots[i].in_use) {
            r->slots[i].gen = (uint16_t)(r->slots[i].gen + 1u);
            if (r->slots[i].gen == 0u) r->slots[i].gen = 1u;
            r->slots[i].dev    = dev;
            r->slots[i].in_use = 1u;
            uint32_t h = ((uint32_t)r->slots[i].gen << 16u) | (i + 1u);
            bs_lock_unlock(&r->lock);
            return h;
        }
    }
    bs_lock_unlock(&r->lock);
    return 0u;
}

static p_d3d8_dev_t *rpc_lookup_dev(p_d3d8_rpc_t *r, uint32_t dev_h) {
    if (!r || dev_h == 0u) return nullptr;
    uint32_t idx = (dev_h & 0xFFFFu) - 1u;
    uint16_t gen = (uint16_t)(dev_h >> 16u);
    if (idx >= P_D3D8_RPC_MAX_DEVS || gen == 0u) return nullptr;
    bs_lock_lock(&r->lock);
    p_d3d8_dev_t *dev =
        (r->slots[idx].in_use && r->slots[idx].gen == gen) ? r->slots[idx].dev : nullptr;
    bs_lock_unlock(&r->lock);
    return dev;
}

static p_d3d8_dev_t *rpc_remove_dev(p_d3d8_rpc_t *r, uint32_t dev_h) {
    if (!r || dev_h == 0u) return nullptr;
    uint32_t idx = (dev_h & 0xFFFFu) - 1u;
    uint16_t gen = (uint16_t)(dev_h >> 16u);
    if (idx >= P_D3D8_RPC_MAX_DEVS || gen == 0u) return nullptr;
    bs_lock_lock(&r->lock);
    p_d3d8_dev_t *dev = nullptr;
    if (r->slots[idx].in_use && r->slots[idx].gen == gen) {
        dev                = r->slots[idx].dev;
        r->slots[idx].dev  = nullptr;
        r->slots[idx].in_use = 0u;
    }
    bs_lock_unlock(&r->lock);
    return dev;
}

/* ---- Group A: Adapter, Caps, Display Modes & Format Queries ---- */

static int op_get_caps(void *vctx, void *caps, uint32_t caps_cap, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    if (!r || !caps || caps_cap < (uint32_t)sizeof(p_d3d8_caps_t)) {
        *out_ret = P_D3D8_ERR_INVALID;
        return BS_FORGE_OK;
    }
    *out_ret = r->ctx->pub_svc.get_caps(r->ctx, (p_d3d8_caps_t *)caps);
    return BS_FORGE_OK;
}

static int op_get_adapter_id(void *vctx, void *id, uint32_t id_cap, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    if (!r || !id || id_cap < (uint32_t)sizeof(p_d3d8_adapter_id_t)) {
        *out_ret = P_D3D8_ERR_INVALID;
        return BS_FORGE_OK;
    }
    *out_ret = r->ctx->pub_svc.get_adapter_id(r->ctx, (p_d3d8_adapter_id_t *)id);
    return BS_FORGE_OK;
}

static int op_enum_modes(void *vctx, void *modes, uint32_t cap, uint32_t *count, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    if (!r) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    *count   = r->ctx->pub_svc.enum_modes(r->ctx, (p_d3d8_display_mode_t *)modes, cap);
    *out_ret = P_D3D8_OK;
    return BS_FORGE_OK;
}

static int op_check_dev_type(void *vctx, uint32_t disp_fmt, uint32_t bb_fmt, uint32_t windowed,
                             int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    *out_ret = r ? r->ctx->pub_svc.check_device_type(r->ctx, disp_fmt, bb_fmt, windowed)
                 : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_check_dev_fmt(void *vctx, uint32_t adapter_fmt, uint32_t usage, uint32_t rtype,
                            uint32_t fmt, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    *out_ret = r ? r->ctx->pub_svc.check_device_format(r->ctx, adapter_fmt, usage, rtype, fmt)
                 : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_check_ds(void *vctx, uint32_t adapter_fmt, uint32_t rt_fmt, uint32_t ds_fmt,
                       int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    *out_ret = r ? r->ctx->pub_svc.check_depth_stencil(r->ctx, adapter_fmt, rt_fmt, ds_fmt)
                 : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_check_msaa(void *vctx, uint32_t fmt, uint32_t samples, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    *out_ret = r ? r->ctx->pub_svc.check_multisample(r->ctx, fmt, samples) : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_get_disp_mode(void *vctx, void *mode, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    *out_ret = (r && mode) ? r->ctx->pub_svc.get_display_mode(r->ctx, (p_d3d8_display_mode_t *)mode)
                           : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

/* ---- Group B: Device Lifecycle, Reset, Scene, Present & Render Targets ---- */

static int op_dev_create(void *vctx, const void *pp, uint32_t *dev_h, uint32_t *bb_h,
                         uint32_t *ds_h, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    *dev_h = 0u;
    *bb_h  = 0u;
    *ds_h  = 0u;
    if (!r || !pp) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    p_d3d8_dev_t *dev = r->ctx->pub_svc.device_create(r->ctx, (const p_d3d8_present_params_t *)pp);
    if (!dev) { *out_ret = P_D3D8_ERR_NOTAVAIL; return BS_FORGE_OK; }
    uint32_t h = rpc_reg_dev(r, dev);
    if (h == 0u) {
        r->ctx->pub_svc.device_destroy(dev);
        *out_ret = P_D3D8_ERR_NOMEM;
        return BS_FORGE_OK;
    }
    *dev_h   = h;
    *bb_h    = r->ctx->pub_svc.device_get_backbuffer(dev);
    *ds_h    = r->ctx->pub_svc.device_get_depth_stencil(dev);
    *out_ret = P_D3D8_OK;
    return BS_FORGE_OK;
}

static int op_dev_destroy(void *vctx, uint32_t dev_h, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_remove_dev(r, dev_h);
    if (!dev) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    r->ctx->pub_svc.device_destroy(dev);
    *out_ret = P_D3D8_OK;
    return BS_FORGE_OK;
}

static int op_reset(void *vctx, uint32_t dev_h, const void *pp, uint32_t *bb_h, uint32_t *ds_h,
                    int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *bb_h = 0u;
    *ds_h = 0u;
    if (!dev || !pp) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    int rc = r->ctx->pub_svc.reset(dev, (const p_d3d8_present_params_t *)pp);
    if (rc == P_D3D8_OK) {
        *bb_h = r->ctx->pub_svc.device_get_backbuffer(dev);
        *ds_h = r->ctx->pub_svc.device_get_depth_stencil(dev);
    }
    *out_ret = rc;
    return BS_FORGE_OK;
}

static int op_begin_scene(void *vctx, uint32_t dev_h) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.begin_scene(dev);
    return BS_FORGE_OK;
}

static int op_end_scene(void *vctx, uint32_t dev_h) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.end_scene(dev);
    return BS_FORGE_OK;
}

static int op_present(void *vctx, uint32_t dev_h, const void *src_rect, const void *dst_rect,
                      int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.present(dev, (const p_d3d8_rect_t *)src_rect,
                                             (const p_d3d8_rect_t *)dst_rect)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_set_rt(void *vctx, uint32_t dev_h, uint32_t rt_tex, uint32_t ds_tex) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.set_render_target(dev, rt_tex, ds_tex);
    return BS_FORGE_OK;
}

static int op_get_rt(void *vctx, uint32_t dev_h, uint32_t *rt_tex, uint32_t *ds_tex,
                     int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *rt_tex  = 0u;
    *ds_tex  = 0u;
    *out_ret = dev ? r->ctx->pub_svc.get_render_target(dev, rt_tex, ds_tex) : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_get_bb(void *vctx, uint32_t dev_h, uint32_t *bb_h, uint32_t *ds_h,
                     int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (!dev) { *bb_h = 0u; *ds_h = 0u; *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    *bb_h    = r->ctx->pub_svc.device_get_backbuffer(dev);
    *ds_h    = r->ctx->pub_svc.device_get_depth_stencil(dev);
    *out_ret = P_D3D8_OK;
    return BS_FORGE_OK;
}

/* ---- Group C: Buffers, Textures & Palettes ---- */

static int op_buf_create(void *vctx, uint32_t dev_h, const void *desc, uint32_t *buf_h,
                         int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *buf_h = 0u;
    if (!dev || !desc) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    *buf_h   = r->ctx->pub_svc.buf_create(dev, (const p_d3d8_buf_desc_t *)desc);
    *out_ret = (*buf_h != 0u) ? P_D3D8_OK : P_D3D8_ERR_NOMEM;
    return BS_FORGE_OK;
}

static int op_buf_upload(void *vctx, uint32_t dev_h, uint32_t buf_h, uint32_t offset,
                         uint32_t length, uint32_t flags, const void *data, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (!dev || buf_h == 0u || (length > 0u && !data)) {
        *out_ret = P_D3D8_ERR_INVALID;
        return BS_FORGE_OK;
    }
    if (length == 0u) { *out_ret = P_D3D8_OK; return BS_FORGE_OK; }
    void *ptr = nullptr;
    int rc = r->ctx->pub_svc.buf_lock(dev, buf_h, offset, length, flags & ~P_D3D8_LOCK_READONLY, &ptr);
    if (rc != P_D3D8_OK || !ptr) {
        *out_ret = (rc != P_D3D8_OK) ? rc : P_D3D8_ERR_INVALID;
        return BS_FORGE_OK;
    }
    (void)bs_mem_copy(r->ctx->host_mem, ptr, length, data, length);
    *out_ret = r->ctx->pub_svc.buf_unlock(dev, buf_h);
    return BS_FORGE_OK;
}

static int op_buf_readback(void *vctx, uint32_t dev_h, uint32_t buf_h, uint32_t offset,
                           uint32_t length, void *dst, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.buf_readback(dev, buf_h, offset, dst, length)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_buf_destroy(void *vctx, uint32_t dev_h, uint32_t buf_h, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (!dev) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    r->ctx->pub_svc.buf_destroy(dev, buf_h);
    *out_ret = P_D3D8_OK;
    return BS_FORGE_OK;
}

static int op_tex_create(void *vctx, uint32_t dev_h, const void *desc, uint32_t *tex_h,
                         int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *tex_h = 0u;
    if (!dev || !desc) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    *tex_h   = r->ctx->pub_svc.tex_create(dev, (const p_d3d8_tex_desc_t *)desc);
    *out_ret = (*tex_h != 0u) ? P_D3D8_OK : P_D3D8_ERR_NOMEM;
    return BS_FORGE_OK;
}

static int op_tex_upload(void *vctx, uint32_t dev_h, uint32_t tex_h, uint32_t mip, uint32_t slice,
                         const void *box, const void *src, uint32_t row_pitch,
                         uint32_t slice_pitch, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.tex_upload(dev, tex_h, mip, slice,
                                                (const p_d3d8_box_t *)box, src,
                                                row_pitch, slice_pitch)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_tex_copy(void *vctx, uint32_t dev_h, uint32_t src_h, uint32_t src_mip,
                       uint32_t src_slice, const void *src_box, uint32_t dst_h, uint32_t dst_mip,
                       uint32_t dst_slice, uint32_t dst_x, uint32_t dst_y, uint32_t dst_z,
                       int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.tex_copy(dev, src_h, src_mip, src_slice,
                                              (const p_d3d8_box_t *)src_box,
                                              dst_h, dst_mip, dst_slice, dst_x, dst_y, dst_z)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_tex_readback(void *vctx, uint32_t dev_h, uint32_t tex_h, uint32_t mip,
                           uint32_t slice, const void *box, void *dst, uint32_t row_pitch,
                           uint32_t slice_pitch, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.tex_readback(dev, tex_h, mip, slice,
                                                  (const p_d3d8_box_t *)box, dst,
                                                  row_pitch, slice_pitch)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_tex_destroy(void *vctx, uint32_t dev_h, uint32_t tex_h, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (!dev) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    r->ctx->pub_svc.tex_destroy(dev, tex_h);
    *out_ret = P_D3D8_OK;
    return BS_FORGE_OK;
}

static int op_pal_set(void *vctx, uint32_t dev_h, uint32_t pal_num, const void *entries,
                      int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && entries)
                   ? r->ctx->pub_svc.palette_set(dev, pal_num, (const p_d3d8_pal_entry_t *)entries)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_pal_get(void *vctx, uint32_t dev_h, uint32_t pal_num, void *out_entries,
                      int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && out_entries)
                   ? r->ctx->pub_svc.palette_get(dev, pal_num, (p_d3d8_pal_entry_t *)out_entries)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_pal_set_cur(void *vctx, uint32_t dev_h, uint32_t pal_num) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.palette_set_current(dev, pal_num);
    return BS_FORGE_OK;
}

static int op_pal_get_cur(void *vctx, uint32_t dev_h, uint32_t *pal_num, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (!dev) { *pal_num = 0u; *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    *pal_num = r->ctx->pub_svc.palette_get_current(dev);
    *out_ret = P_D3D8_OK;
    return BS_FORGE_OK;
}

/* ---- Group D: Shaders ---- */

static int op_vs_create(void *vctx, uint32_t dev_h, const void *decl, uint32_t decl_dwords,
                        const void *func, uint32_t func_dwords, uint32_t *vs_h, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *vs_h = 0u;
    if (!dev || !decl) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    *vs_h    = r->ctx->pub_svc.vs_create(dev, (const uint32_t *)decl, decl_dwords,
                                         (const uint32_t *)func, func_dwords);
    *out_ret = (*vs_h != 0u) ? P_D3D8_OK : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_vs_destroy(void *vctx, uint32_t dev_h, uint32_t vs_h, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (!dev) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    r->ctx->pub_svc.vs_destroy(dev, vs_h);
    *out_ret = P_D3D8_OK;
    return BS_FORGE_OK;
}

static int op_ps_create(void *vctx, uint32_t dev_h, const void *func, uint32_t func_dwords,
                        uint32_t *ps_h, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *ps_h = 0u;
    if (!dev || !func) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    *ps_h    = r->ctx->pub_svc.ps_create(dev, (const uint32_t *)func, func_dwords);
    *out_ret = (*ps_h != 0u) ? P_D3D8_OK : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_ps_destroy(void *vctx, uint32_t dev_h, uint32_t ps_h, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (!dev) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    r->ctx->pub_svc.ps_destroy(dev, ps_h);
    *out_ret = P_D3D8_OK;
    return BS_FORGE_OK;
}

/* ---- Group E: Render State, TSS, Transforms, Lights, Clip, Gamma & Streams ---- */

static int op_set_rs(void *vctx, uint32_t dev_h, uint32_t state, uint32_t value) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.set_render_state(dev, state, value);
    return BS_FORGE_OK;
}

static int op_get_rs(void *vctx, uint32_t dev_h, uint32_t state, uint32_t *value,
                     int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *value   = 0u;
    *out_ret = dev ? r->ctx->pub_svc.get_render_state(dev, state, value) : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_set_tss(void *vctx, uint32_t dev_h, uint32_t stage, uint32_t type, uint32_t value) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.set_tss(dev, stage, type, value);
    return BS_FORGE_OK;
}

static int op_get_tss(void *vctx, uint32_t dev_h, uint32_t stage, uint32_t type, uint32_t *value,
                      int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *value   = 0u;
    *out_ret = dev ? r->ctx->pub_svc.get_tss(dev, stage, type, value) : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_set_vp(void *vctx, uint32_t dev_h, uint32_t x, uint32_t y, uint32_t width,
                     uint32_t height, float min_z, float max_z) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) {
        p_d3d8_viewport_t vp = { x, y, width, height, min_z, max_z };
        (void)r->ctx->pub_svc.set_viewport(dev, &vp);
    }
    return BS_FORGE_OK;
}

static int op_get_vp(void *vctx, uint32_t dev_h, void *vp, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && vp) ? r->ctx->pub_svc.get_viewport(dev, (p_d3d8_viewport_t *)vp)
                           : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_set_xform(void *vctx, uint32_t dev_h, uint32_t state, const void *mat,
                        int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && mat) ? r->ctx->pub_svc.set_transform(dev, state, (const p_d3d8_matrix_t *)mat)
                            : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_get_xform(void *vctx, uint32_t dev_h, uint32_t state, void *mat, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && mat) ? r->ctx->pub_svc.get_transform(dev, state, (p_d3d8_matrix_t *)mat)
                            : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_mul_xform(void *vctx, uint32_t dev_h, uint32_t state, const void *mat,
                        int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && mat)
                   ? r->ctx->pub_svc.multiply_transform(dev, state, (const p_d3d8_matrix_t *)mat)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_set_mat(void *vctx, uint32_t dev_h, const void *mat, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && mat) ? r->ctx->pub_svc.set_material(dev, (const p_d3d8_material_t *)mat)
                            : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_get_mat(void *vctx, uint32_t dev_h, void *mat, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && mat) ? r->ctx->pub_svc.get_material(dev, (p_d3d8_material_t *)mat)
                            : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_set_light(void *vctx, uint32_t dev_h, uint32_t index, const void *light,
                        int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && light) ? r->ctx->pub_svc.set_light(dev, index, (const p_d3d8_light_t *)light)
                              : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_get_light(void *vctx, uint32_t dev_h, uint32_t index, void *light,
                        int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && light) ? r->ctx->pub_svc.get_light(dev, index, (p_d3d8_light_t *)light)
                              : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_light_en(void *vctx, uint32_t dev_h, uint32_t index, uint32_t enable) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.light_enable(dev, index, enable);
    return BS_FORGE_OK;
}

static int op_get_light_en(void *vctx, uint32_t dev_h, uint32_t index, uint32_t *enable,
                           int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *enable  = 0u;
    *out_ret = dev ? r->ctx->pub_svc.get_light_enable(dev, index, enable) : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_set_clip_plane(void *vctx, uint32_t dev_h, uint32_t index,
                             float a, float b, float c, float d) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) {
        float plane[4] = { a, b, c, d };
        (void)r->ctx->pub_svc.set_clip_plane(dev, index, plane);
    }
    return BS_FORGE_OK;
}

static int op_get_clip_plane(void *vctx, uint32_t dev_h, uint32_t index, void *plane,
                             int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && plane) ? r->ctx->pub_svc.get_clip_plane(dev, index, (float *)plane)
                              : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_set_clip_status(void *vctx, uint32_t dev_h, uint32_t clip_union,
                              uint32_t clip_inter) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) {
        p_d3d8_clip_status_t st = { clip_union, clip_inter };
        (void)r->ctx->pub_svc.set_clip_status(dev, &st);
    }
    return BS_FORGE_OK;
}

static int op_get_clip_status(void *vctx, uint32_t dev_h, uint32_t *clip_union,
                              uint32_t *clip_inter, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *clip_union = 0u;
    *clip_inter = 0u;
    if (!dev) { *out_ret = P_D3D8_ERR_INVALID; return BS_FORGE_OK; }
    p_d3d8_clip_status_t st;
    int rc = r->ctx->pub_svc.get_clip_status(dev, &st);
    if (rc == P_D3D8_OK) {
        *clip_union = st.clip_union;
        *clip_inter = st.clip_intersection;
    }
    *out_ret = rc;
    return BS_FORGE_OK;
}

static int op_set_tex(void *vctx, uint32_t dev_h, uint32_t stage, uint32_t tex_h) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.set_texture(dev, stage, tex_h);
    return BS_FORGE_OK;
}

static int op_set_stream(void *vctx, uint32_t dev_h, uint32_t stream, uint32_t vb_h,
                         uint32_t stride) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.set_stream_source(dev, stream, vb_h, stride);
    return BS_FORGE_OK;
}

static int op_set_indices(void *vctx, uint32_t dev_h, uint32_t ib_h, uint32_t base_vtx) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.set_indices(dev, ib_h, base_vtx);
    return BS_FORGE_OK;
}

static int op_set_vs(void *vctx, uint32_t dev_h, uint32_t fvf_or_handle, uint32_t is_handle) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.set_vertex_shader(dev, fvf_or_handle, is_handle);
    return BS_FORGE_OK;
}

static int op_set_vs_const(void *vctx, uint32_t dev_h, uint32_t reg, const void *data,
                           uint32_t vec4_count, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.set_vs_const(dev, reg, (const float *)data, vec4_count)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_get_vs_const(void *vctx, uint32_t dev_h, uint32_t reg, void *out_data,
                           uint32_t vec4_count, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.get_vs_const(dev, reg, (float *)out_data, vec4_count)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_set_ps(void *vctx, uint32_t dev_h, uint32_t ps_h) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.set_pixel_shader(dev, ps_h);
    return BS_FORGE_OK;
}

static int op_set_ps_const(void *vctx, uint32_t dev_h, uint32_t reg, const void *data,
                           uint32_t vec4_count, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.set_ps_const(dev, reg, (const float *)data, vec4_count)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_get_ps_const(void *vctx, uint32_t dev_h, uint32_t reg, void *out_data,
                           uint32_t vec4_count, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.get_ps_const(dev, reg, (float *)out_data, vec4_count)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_set_gamma(void *vctx, uint32_t dev_h, const void *ramp, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && ramp) ? r->ctx->pub_svc.set_gamma_ramp(dev, (const p_d3d8_gamma_ramp_t *)ramp)
                             : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_get_gamma(void *vctx, uint32_t dev_h, void *ramp, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && ramp) ? r->ctx->pub_svc.get_gamma_ramp(dev, (p_d3d8_gamma_ramp_t *)ramp)
                             : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

/* ---- Group F: State Blocks ---- */

static int op_sb_begin(void *vctx, uint32_t dev_h) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.sb_begin(dev);
    return BS_FORGE_OK;
}

static int op_sb_end(void *vctx, uint32_t dev_h, uint32_t *sb_h, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *sb_h = dev ? r->ctx->pub_svc.sb_end(dev) : 0u;
    *out_ret = (*sb_h != 0u) ? P_D3D8_OK : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_sb_create(void *vctx, uint32_t dev_h, uint32_t sb_type, uint32_t *sb_h,
                        int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *sb_h = dev ? r->ctx->pub_svc.sb_create(dev, sb_type) : 0u;
    *out_ret = (*sb_h != 0u) ? P_D3D8_OK : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_sb_apply(void *vctx, uint32_t dev_h, uint32_t sb_h) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.sb_apply(dev, sb_h);
    return BS_FORGE_OK;
}

static int op_sb_capture(void *vctx, uint32_t dev_h, uint32_t sb_h) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.sb_capture(dev, sb_h);
    return BS_FORGE_OK;
}

static int op_sb_delete(void *vctx, uint32_t dev_h, uint32_t sb_h) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) r->ctx->pub_svc.sb_delete(dev, sb_h);
    return BS_FORGE_OK;
}

/* ---- Group G: Clears, Draws, Patches & ProcessVertices ---- */

static int op_clear_full(void *vctx, uint32_t dev_h, uint32_t flags, uint32_t argb_color,
                         float z, uint32_t stencil) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.clear(dev, 0u, nullptr, flags, argb_color, z, stencil);
    return BS_FORGE_OK;
}

static int op_clear_rects(void *vctx, uint32_t dev_h, uint32_t rect_count, const void *rects,
                          uint32_t flags, uint32_t argb_color, float z, uint32_t stencil,
                          int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.clear(dev, rect_count, (const p_d3d8_rect_t *)rects,
                                           flags, argb_color, z, stencil)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_draw_prim(void *vctx, uint32_t dev_h, uint32_t prim_type, uint32_t start_vtx,
                        uint32_t prim_count) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) (void)r->ctx->pub_svc.draw_prim(dev, prim_type, start_vtx, prim_count);
    return BS_FORGE_OK;
}

static int op_draw_idx_prim(void *vctx, uint32_t dev_h, uint32_t prim_type, uint32_t min_idx,
                            uint32_t num_verts, uint32_t start_idx, uint32_t prim_count) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) {
        (void)r->ctx->pub_svc.draw_indexed_prim(dev, prim_type, min_idx, num_verts,
                                                start_idx, prim_count);
    }
    return BS_FORGE_OK;
}

static int op_draw_prim_up(void *vctx, uint32_t dev_h, uint32_t prim_type, uint32_t prim_count,
                           const void *vtx_data, uint32_t stride, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.draw_prim_up(dev, prim_type, prim_count, vtx_data, stride)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_draw_idx_prim_up(void *vctx, uint32_t dev_h, uint32_t prim_type, uint32_t min_idx,
                               uint32_t num_verts, uint32_t prim_count, const void *idx_data,
                               uint32_t idx_fmt, const void *vtx_data, uint32_t stride,
                               int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.draw_indexed_prim_up(dev, prim_type, min_idx, num_verts,
                                                          prim_count, idx_data, idx_fmt,
                                                          vtx_data, stride)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_draw_rect_patch(void *vctx, uint32_t dev_h, uint32_t handle, const void *num_segs,
                              const void *info, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && num_segs)
                   ? r->ctx->pub_svc.draw_rect_patch(dev, handle, (const float *)num_segs,
                                                     (const p_d3d8_rectpatch_info_t *)info)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_draw_tri_patch(void *vctx, uint32_t dev_h, uint32_t handle, const void *num_segs,
                             const void *info, int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = (dev && num_segs)
                   ? r->ctx->pub_svc.draw_tri_patch(dev, handle, (const float *)num_segs,
                                                    (const p_d3d8_tripatch_info_t *)info)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

static int op_delete_patch(void *vctx, uint32_t dev_h, uint32_t handle) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    if (dev) r->ctx->pub_svc.delete_patch(dev, handle);
    return BS_FORGE_OK;
}

static int op_process_verts(void *vctx, uint32_t dev_h, uint32_t src_start, uint32_t dst_idx,
                            uint32_t vtx_count, uint32_t dst_vb_h, uint32_t flags,
                            int32_t *out_ret) {
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)vctx;
    p_d3d8_dev_t *dev = rpc_lookup_dev(r, dev_h);
    *out_ret = dev ? r->ctx->pub_svc.process_vertices(dev, src_start, dst_idx, vtx_count,
                                                      dst_vb_h, flags)
                   : P_D3D8_ERR_INVALID;
    return BS_FORGE_OK;
}

/* ---- Immutable Operations Table & Lifecycle ---- */

static const p_d3d8_wine_ops_t kD3d8WineOps = {
    .D3d8RpcGetCaps           = op_get_caps,
    .D3d8RpcGetAdapterId      = op_get_adapter_id,
    .D3d8RpcEnumModes         = op_enum_modes,
    .D3d8RpcCheckDeviceType   = op_check_dev_type,
    .D3d8RpcCheckDeviceFormat = op_check_dev_fmt,
    .D3d8RpcCheckDepthStencil = op_check_ds,
    .D3d8RpcCheckMultisample  = op_check_msaa,
    .D3d8RpcGetDisplayMode    = op_get_disp_mode,
    .D3d8RpcDeviceCreate      = op_dev_create,
    .D3d8RpcDeviceDestroy     = op_dev_destroy,
    .D3d8RpcReset             = op_reset,
    .D3d8RpcBeginScene        = op_begin_scene,
    .D3d8RpcEndScene          = op_end_scene,
    .D3d8RpcPresent           = op_present,
    .D3d8RpcSetRenderTarget   = op_set_rt,
    .D3d8RpcGetRenderTarget   = op_get_rt,
    .D3d8RpcGetBackBuffer     = op_get_bb,
    .D3d8RpcBufCreate         = op_buf_create,
    .D3d8RpcBufUpload         = op_buf_upload,
    .D3d8RpcBufReadback       = op_buf_readback,
    .D3d8RpcBufDestroy        = op_buf_destroy,
    .D3d8RpcTexCreate         = op_tex_create,
    .D3d8RpcTexUpload         = op_tex_upload,
    .D3d8RpcTexCopy           = op_tex_copy,
    .D3d8RpcTexReadback       = op_tex_readback,
    .D3d8RpcTexDestroy        = op_tex_destroy,
    .D3d8RpcPaletteSet        = op_pal_set,
    .D3d8RpcPaletteGet        = op_pal_get,
    .D3d8RpcPaletteSetCurrent = op_pal_set_cur,
    .D3d8RpcPaletteGetCurrent = op_pal_get_cur,
    .D3d8RpcVsCreate          = op_vs_create,
    .D3d8RpcVsDestroy         = op_vs_destroy,
    .D3d8RpcPsCreate          = op_ps_create,
    .D3d8RpcPsDestroy         = op_ps_destroy,
    .D3d8RpcSetRenderState    = op_set_rs,
    .D3d8RpcGetRenderState    = op_get_rs,
    .D3d8RpcSetTss            = op_set_tss,
    .D3d8RpcGetTss            = op_get_tss,
    .D3d8RpcSetViewport       = op_set_vp,
    .D3d8RpcGetViewport       = op_get_vp,
    .D3d8RpcSetTransform      = op_set_xform,
    .D3d8RpcGetTransform      = op_get_xform,
    .D3d8RpcMultiplyTransform = op_mul_xform,
    .D3d8RpcSetMaterial       = op_set_mat,
    .D3d8RpcGetMaterial       = op_get_mat,
    .D3d8RpcSetLight          = op_set_light,
    .D3d8RpcGetLight          = op_get_light,
    .D3d8RpcLightEnable       = op_light_en,
    .D3d8RpcGetLightEnable    = op_get_light_en,
    .D3d8RpcSetClipPlane      = op_set_clip_plane,
    .D3d8RpcGetClipPlane      = op_get_clip_plane,
    .D3d8RpcSetClipStatus     = op_set_clip_status,
    .D3d8RpcGetClipStatus     = op_get_clip_status,
    .D3d8RpcSetTexture        = op_set_tex,
    .D3d8RpcSetStreamSource   = op_set_stream,
    .D3d8RpcSetIndices        = op_set_indices,
    .D3d8RpcSetVertexShader   = op_set_vs,
    .D3d8RpcSetVsConst        = op_set_vs_const,
    .D3d8RpcGetVsConst        = op_get_vs_const,
    .D3d8RpcSetPixelShader    = op_set_ps,
    .D3d8RpcSetPsConst        = op_set_ps_const,
    .D3d8RpcGetPsConst        = op_get_ps_const,
    .D3d8RpcSetGammaRamp      = op_set_gamma,
    .D3d8RpcGetGammaRamp      = op_get_gamma,
    .D3d8RpcSbBegin           = op_sb_begin,
    .D3d8RpcSbEnd             = op_sb_end,
    .D3d8RpcSbCreate          = op_sb_create,
    .D3d8RpcSbApply           = op_sb_apply,
    .D3d8RpcSbCapture         = op_sb_capture,
    .D3d8RpcSbDelete          = op_sb_delete,
    .D3d8RpcClearFull         = op_clear_full,
    .D3d8RpcClearRects        = op_clear_rects,
    .D3d8RpcDrawPrim          = op_draw_prim,
    .D3d8RpcDrawIndexedPrim   = op_draw_idx_prim,
    .D3d8RpcDrawPrimUp        = op_draw_prim_up,
    .D3d8RpcDrawIndexedPrimUp = op_draw_idx_prim_up,
    .D3d8RpcDrawRectPatch     = op_draw_rect_patch,
    .D3d8RpcDrawTriPatch      = op_draw_tri_patch,
    .D3d8RpcDeletePatch       = op_delete_patch,
    .D3d8RpcProcessVertices   = op_process_verts,
};

p_d3d8_rpc_t *p_d3d8_rpc_create(p_d3d8_ctx_t *ctx) {
    if (!ctx) return nullptr;
    p_d3d8_rpc_t *r = (p_d3d8_rpc_t *)bs_mem_host_calloc(ctx->host_mem, 1u, sizeof(*r));
    if (!r) return nullptr;
    r->ctx  = ctx;
    r->lock = (bs_lock_t)BS_LOCK_INIT;
    p_d3d8_wine_init_rpc(&r->wine_rpc, &kD3d8WineOps, r);
    return r;
}

void p_d3d8_rpc_destroy(p_d3d8_rpc_t *rpc) {
    if (!rpc || !rpc->ctx) return;
    bs_mem_host_free(rpc->ctx->host_mem, rpc);
}

const bs_guest_rpc_service_v1_t *p_d3d8_rpc_get_service(const p_d3d8_rpc_t *rpc) {
    return rpc ? &rpc->wine_rpc.service : nullptr;
}
