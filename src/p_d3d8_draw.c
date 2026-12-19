/*
 * d3d8.patron/src/p_d3d8_draw.c
 * Pure-C23 Direct3D 8.1 Anvil Render Passes, Deferred & Smelter Sub-Rect Clears,
 * GPU Ring Buffer, GPU Triangle-Fan Expansion, P8/A8P8 Palette Expansion,
 * FFP / Programmable / Patch Draws, Reset, and "forge.display.v1" Presentation.
 *
 * ZERO legacy mtlhal::IDevice, ZERO mutable globals, ZERO raw libc, ZERO C++.
 */
#include "p_d3d8_internal.h"

#include <stddef.h>
#include <stdint.h>

#define D3D8_FAN_IB_INIT     (256u * 1024u)
#define D3D8_PAL_CACHE_SLOTS 16u

typedef struct d3d8_pal_cache_ent {
    uint32_t  tex_handle;
    uint64_t  tex_ver;
    uint64_t  pal_ver;
    uint32_t  alpha_mode;
    uint32_t  width;
    uint32_t  height;
    uint32_t  mips;
    bs_tex_id expanded_tex;
} d3d8_pal_cache_ent_t;

struct p_d3d8_draw_ctx {
    p_d3d8_dev_t          *dev;
    bs_anvil_stream_t     *anvil_stream;
    bs_buf_id              fan_ib_buf;
    uint32_t               fan_ib_cap;
    p_d3d8_transient_tex_t resolve_tex;
    p_d3d8_transient_tex_t present_tex;
    p_d3d8_transient_tex_t pfx_out_tex;
    d3d8_pal_cache_ent_t   pal_cache[D3D8_PAL_CACHE_SLOTS];
    uint32_t               pal_rr;
    uint32_t               frame_index;
    bs_pass_sig_t          active_sig;
    uint8_t               in_scene;
    uint8_t               pass_open;
    uint8_t               resolve_dirty;
    uint8_t               _pad;
    uint32_t              pass_rt_h;
    uint32_t              pass_ds_h;
};

static uint32_t mip_dim(uint32_t base, uint32_t mip) {
    uint32_t d = (mip < 32u) ? (base >> mip) : 0u;
    return d ? d : 1u;
}

static void unpack_argb(uint32_t argb, float out[4]) {
    out[0] = (float)((argb >> 16) & 0xFFu) / 255.0f;
    out[1] = (float)((argb >> 8) & 0xFFu) / 255.0f;
    out[2] = (float)(argb & 0xFFu) / 255.0f;
    out[3] = (float)((argb >> 24) & 0xFFu) / 255.0f;
}

static uint32_t prim_vertex_count(uint32_t prim_type, uint32_t prim_count) {
    if (prim_count == 0u) return 0u;
    if (prim_type == P_D3D8_PT_POINTLIST)     return prim_count;
    if (prim_type == P_D3D8_PT_LINELIST)      return prim_count * 2u;
    if (prim_type == P_D3D8_PT_LINESTRIP)     return prim_count + 1u;
    if (prim_type == P_D3D8_PT_TRIANGLELIST)  return prim_count * 3u;
    if (prim_type == P_D3D8_PT_TRIANGLESTRIP) return prim_count + 2u;
    if (prim_type == P_D3D8_PT_TRIANGLEFAN)   return prim_count + 2u;
    return 0u;
}

static uint32_t d3d_to_core_prim(uint32_t prim_type) {
    if (prim_type == P_D3D8_PT_POINTLIST)     return BS_CORE_PRIM_POINT;
    if (prim_type == P_D3D8_PT_LINELIST)      return BS_CORE_PRIM_LINE;
    if (prim_type == P_D3D8_PT_LINESTRIP)     return BS_CORE_PRIM_LINE_STRIP;
    if (prim_type == P_D3D8_PT_TRIANGLESTRIP) return BS_CORE_PRIM_TRIANGLE_STRIP;
    return BS_CORE_PRIM_TRIANGLE;
}

/* ============================================================================
 * Lifecycle & GPU Ring / Aux Resource Helpers
 * ============================================================================ */
p_d3d8_draw_ctx_t *p_d3d8_draw_ctx_create(p_d3d8_dev_t *dev) {
    if (!dev || !dev->ctx) return nullptr;
    p_d3d8_ctx_t *c  = dev->ctx;
    bs_mem_t     *hm = c->host_mem;
    p_d3d8_draw_ctx_t *dc = (p_d3d8_draw_ctx_t *)bs_mem_host_calloc(hm, 1u, sizeof(*dc));
    if (!dc) return nullptr;
    dc->dev          = dev;
    dc->anvil_stream = (c->anvil && c->frame.stream_create)
                           ? c->frame.stream_create(c->anvil) : nullptr;
    if (!dc->anvil_stream) {
        bs_mem_host_free(hm, dc);
        return nullptr;
    }

    dc->fan_ib_buf = c->res_svc->vt->create_buf(c->res_svc->res, D3D8_FAN_IB_INIT, nullptr, 0u);
    if (!BS_BUF_ID_IS_VALID(dc->fan_ib_buf)) {
        p_d3d8_draw_ctx_destroy(dc);
        return nullptr;
    }
    dc->fan_ib_cap = D3D8_FAN_IB_INIT;
    return dc;
}

void p_d3d8_draw_ctx_destroy(p_d3d8_draw_ctx_t *dc) {
    if (!dc || !dc->dev || !dc->dev->ctx) return;
    p_d3d8_ctx_t *c = dc->dev->ctx;
    uint64_t ser    = p_d3d8_retire_serial(c);
    if (dc->anvil_stream && c->frame.stream_destroy) {
        c->frame.stream_destroy(dc->anvil_stream);
        dc->anvil_stream = nullptr;
    }
    for (uint32_t i = 0u; i < D3D8_PAL_CACHE_SLOTS; i++) {
        if (BS_TEX_ID_IS_VALID(dc->pal_cache[i].expanded_tex)) {
            c->res_svc->vt->destroy_tex(c->res_svc->res, dc->pal_cache[i].expanded_tex, ser);
        }
    }
    p_d3d8_transient_tex_release(dc->dev, &dc->resolve_tex, 1);
    p_d3d8_transient_tex_release(dc->dev, &dc->present_tex, 1);
    p_d3d8_transient_tex_release(dc->dev, &dc->pfx_out_tex, 1);
    if (BS_BUF_ID_IS_VALID(dc->fan_ib_buf)) c->res_svc->vt->destroy_buf(c->res_svc->res, dc->fan_ib_buf, ser);
    bs_mem_host_free(c->host_mem, dc);
}

static int draw_stream_has_slot_clear(p_d3d8_ctx_t *c, const bs_anvil_stream_t *st, uint32_t aslot) {
    if (!c || !st || aslot == 0u) return 0;
    if (c->frame.stream_pending_color_count && c->frame.stream_pending_color_slot) {
        uint32_t n = c->frame.stream_pending_color_count(st);
        for (uint32_t i = 0u; i < n; i++) {
            if (c->frame.stream_pending_color_slot(st, i) == aslot) return 1;
        }
    }
    if (c->frame.stream_pending_depth_info) {
        uint32_t dslot = 0u;
        if (c->frame.stream_pending_depth_info(st, &dslot) != 0 && dslot == aslot) return 1;
    }
    return 0;
}

void p_d3d8_draw_on_tex_destroyed(p_d3d8_dev_t *dev, uint32_t tex_handle) {
    if (!dev || !dev->draw || tex_handle == 0u) return;
    p_d3d8_draw_ctx_t *dc = dev->draw;
    p_d3d8_ctx_t      *c  = dev->ctx;
    uint32_t aslot = 0u;
    (void)p_d3d8_res_get_tex_meta(dev->res, tex_handle, nullptr, nullptr, &aslot);
    if ((dc->pass_open && (dc->pass_rt_h == tex_handle || dc->pass_ds_h == tex_handle)) ||
        draw_stream_has_slot_clear(c, dc->anvil_stream, aslot)) {
        p_d3d8_draw_flush_pass(dev);
    }
    if (dev->bind) p_d3d8_bind_on_tex_changed(dev->bind);
    uint64_t ser = p_d3d8_retire_serial(c) + (dev->enc_open ? 1ull : 0ull);
    for (uint32_t i = 0u; i < D3D8_PAL_CACHE_SLOTS; i++) {
        if (dc->pal_cache[i].tex_handle == tex_handle) {
            if (BS_TEX_ID_IS_VALID(dc->pal_cache[i].expanded_tex)) {
                c->res_svc->vt->destroy_tex(c->res_svc->res, dc->pal_cache[i].expanded_tex, ser);
            }
            (void)bs_mem_zero(c->host_mem, &dc->pal_cache[i], sizeof(dc->pal_cache[i]));
        }
    }
}

static void bind_arg_buf(p_d3d8_ctx_t *c, uint32_t slot, bs_buf_id bid, uint32_t byte_off) {
    bs_core_cmd_arg_ids_t a;
    (void)bs_mem_zero(c->host_mem, &a, sizeof(a));
    a.arg_kind      = BS_CORE_ARG_BUFFER;
    a.binding_index = slot;
    a.byte_offset   = byte_off;
    a.diag_slot     = 1u;
    a.handle_raw    = bid.raw;
    c->frame.enc_set_arg(c->enc, &a);
}

static void bind_arg_tex(p_d3d8_ctx_t *c, uint32_t slot, bs_tex_id tid) {
    bs_core_cmd_arg_ids_t a;
    (void)bs_mem_zero(c->host_mem, &a, sizeof(a));
    a.arg_kind      = BS_CORE_ARG_TEXTURE;
    a.binding_index = slot;
    a.diag_slot     = 1u;
    a.handle_raw    = tid.raw;
    c->frame.enc_set_arg(c->enc, &a);
}

static void bind_arg_smp(p_d3d8_ctx_t *c, uint32_t slot, bs_smp_id sid) {
    bs_core_cmd_arg_ids_t a;
    (void)bs_mem_zero(c->host_mem, &a, sizeof(a));
    a.arg_kind      = BS_CORE_ARG_SAMPLER;
    a.binding_index = slot;
    a.diag_slot     = 1u;
    a.handle_raw    = sid.raw;
    c->frame.enc_set_arg(c->enc, &a);
}

static bs_tex_id ensure_transient_tex(p_d3d8_dev_t *dev, p_d3d8_transient_tex_t *cur,
                                      uint32_t w, uint32_t h, uint32_t mtl_fmt,
                                      uint32_t usage_flags) {
    if (BS_TEX_ID_IS_VALID(cur->tex) && cur->width == w && cur->height == h &&
        cur->mtl_fmt == mtl_fmt) {
        return cur->tex;
    }
    p_d3d8_ctx_t *c = dev->ctx;
    p_d3d8_transient_tex_release(dev, cur, 0);
    bs_core_texture_desc_t td;
    (void)bs_mem_zero(c->host_mem, &td, sizeof(td));
    td.width        = w;
    td.height       = h;
    td.pixel_format = mtl_fmt;
    td.mip_levels   = 1u;
    td.sample_count = 1u;
    td.usage_flags  = usage_flags;
    if (!p_d3d8_transient_tex_alloc(c, &td, cur)) {
        return (bs_tex_id){ 0ull };
    }
    return cur->tex;
}

/* ============================================================================
 * Anvil Render Pass Management, bs_pass_sig_t & Stream Deferred Clear Folding
 * ============================================================================ */
static int draw_open_pass(p_d3d8_dev_t *dev, uint32_t rt_h, uint32_t ds_h) {
    p_d3d8_ctx_t      *c  = dev->ctx;
    p_d3d8_draw_ctx_t *dc = dev->draw;
    p_d3d8_tex_desc_t rt_d, ds_d;
    const p_d3d8_fmt_info_t *rt_f = nullptr, *ds_f = nullptr;
    uint32_t rt_aslot = 0u, ds_aslot = 0u;
    if (!rt_h || !p_d3d8_res_get_tex_meta(dev->res, rt_h, &rt_d, &rt_f, &rt_aslot)) {
        return P_D3D8_ERR_INVALID;
    }
    bs_tex_id rt_tid = p_d3d8_res_get_gpu_tex(dev->res, rt_h);
    if (!BS_TEX_ID_IS_VALID(rt_tid)) return P_D3D8_ERR_INVALID;

    int has_ds = (ds_h != 0u && p_d3d8_res_get_tex_meta(dev->res, ds_h, &ds_d, &ds_f, &ds_aslot));
    bs_tex_id ds_tid = has_ds ? p_d3d8_res_get_gpu_tex(dev->res, ds_h) : (bs_tex_id){ 0ull };
    if (has_ds && !BS_TEX_ID_IS_VALID(ds_tid)) has_ds = 0;

    bs_pass_sig_t sig;
    (void)bs_mem_zero(c->host_mem, &sig, sizeof(sig));
    sig.color_fmts[0] = (uint16_t)rt_f->mtl_fmt;
    sig.depth_fmt     = has_ds ? (uint16_t)ds_f->mtl_fmt : 0u;
    sig.stencil_fmt   = (has_ds && (ds_f->flags & P_D3D8_FMT_FLAG_STENCIL))
                            ? (uint16_t)ds_f->mtl_fmt : 0u;
    sig.sample_count  = rt_d.sample_count ? (uint8_t)rt_d.sample_count : 1u;
    sig.valid         = 1u;

    uint32_t tile_bytes = 0u;
    if (c->frame.tile_budget_fits_for &&
        !c->frame.tile_budget_fits_for(c->anvil, &sig, 0u, &tile_bytes)) {
        bs_nibbler_fault(c->nibbler, P_D3D8_NIB_DOMAIN, BS_NIB_LEVEL_WARN,
                         "tbdr_tile_budget_exceeded", __func__, rt_f->mtl_fmt,
                         (uint32_t)sig.sample_count, BS_NIB_FMT_U32, "tile_bytes", tile_bytes);
    }

    p_d3d8_enc_ensure_open(dev);

    bs_core_pass_desc_t pd;
    bs_anvil_pass_ids_t ids;
    (void)bs_mem_zero(c->host_mem, &pd, sizeof(pd));
    (void)bs_mem_zero(c->host_mem, &ids, sizeof(ids));

    ids.color_id        = rt_tid;
    ids.color_requested = 1u;
    pd.color_tex_slot   = rt_aslot;
    pd.store_action     = BS_CORE_STORE_STORE;

    float clr_rgba[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    int   consumed_c  = 0;
    if (dc->anvil_stream && rt_aslot != 0u && c->frame.stream_consume_clear &&
        c->frame.stream_consume_clear(dc->anvil_stream, rt_aslot, clr_rgba)) {
        pd.load_action = BS_CORE_LOAD_CLEAR;
        (void)bs_mem_copy(c->host_mem, pd.clear_rgba, 16u, clr_rgba, 16u);
        consumed_c = 1;
    } else {
        pd.load_action = BS_CORE_LOAD_LOAD;
    }

    int did_resolve = 0;
    if (rt_h == dev->bb_tex_handle && rt_d.sample_count > 1u) {
        bs_tex_id res_t = ensure_transient_tex(dev, &dc->resolve_tex, rt_d.width, rt_d.height,
                                               rt_f->mtl_fmt, 1u | 2u | (1u << 16));
        if (BS_TEX_ID_IS_VALID(res_t)) {
            ids.resolve_id        = res_t;
            ids.resolve_requested = 1u;
            did_resolve           = 1;
        }
    }

    int dkind = 0;
    if (has_ds) {
        ids.depth_id        = ds_tid;
        ids.depth_requested = 1u;
        pd.depth_tex_slot   = ds_aslot;
        float    clr_z  = 1.0f;
        uint32_t clr_sp = 0u;
        if (dc->anvil_stream && ds_aslot != 0u && c->frame.stream_consume_depth_clear) {
            dkind = c->frame.stream_consume_depth_clear(dc->anvil_stream, ds_aslot, &clr_z, &clr_sp);
        }
        uint32_t d_la = (dkind == 1) ? BS_CORE_LOAD_CLEAR : BS_CORE_LOAD_LOAD;
        if (ds_f->flags & P_D3D8_FMT_FLAG_STENCIL) {
            uint32_t s_la = (dkind != 0 && (clr_sp & BS_CORE_DS_LOAD_STENCIL_VALID) &&
                             (((clr_sp >> 4) & 3u) == BS_CORE_LOAD_CLEAR))
                                ? BS_CORE_LOAD_CLEAR : BS_CORE_LOAD_LOAD;
            uint32_t s_val = (clr_sp >> 16) & 0xFFu;
            pd.depth_load_action  = d_la | BS_CORE_DS_LOAD_STENCIL_VALID | (s_la << 4) | (s_val << 16);
            pd.depth_store_action = BS_CORE_STORE_STORE | BS_CORE_DS_LOAD_STENCIL_VALID |
                                    (BS_CORE_STORE_STORE << 4);
        } else {
            pd.depth_load_action  = d_la;
            pd.depth_store_action = BS_CORE_STORE_STORE;
        }
        pd.clear_depth = clr_z;
    }

    /* Flush any unrelated deferred clears on other targets before opening this pass */
    if (dc->anvil_stream && c->frame.stream_has_pending_clears &&
        c->frame.stream_has_pending_clears(dc->anvil_stream) && c->frame.stream_flush_clears) {
        c->frame.stream_flush_clears(dc->anvil_stream, c->enc);
    }

    if (c->frame.optimize_pass_ops) {
        c->frame.optimize_pass_ops(c->anvil, &pd, rt_aslot, has_ds ? ds_aslot : 0u,
                                   nullptr, 1, 0, 0, 0u);
    }

    if (c->frame.emit_begin_pass(c->anvil, c->enc, &pd, nullptr, &ids) != BS_ANVIL_OK) {
        return P_D3D8_ERR_GPU;
    }
    if (consumed_c && rt_aslot != 0u && c->frame.mark_tex_cleared) {
        c->frame.mark_tex_cleared(c->anvil, rt_aslot);
    }
    if (has_ds && dkind != 0 && ds_aslot != 0u && c->frame.mark_tex_cleared) {
        c->frame.mark_tex_cleared(c->anvil, ds_aslot);
    }
    if (did_resolve) dc->resolve_dirty = 0u;
    dc->active_sig = sig;
    dc->pass_open  = 1u;
    dc->pass_rt_h  = rt_h;
    dc->pass_ds_h  = ds_h;
    if (dev->bind) p_d3d8_bind_begin_pass(dev->bind);
    return P_D3D8_OK;
}

static void draw_close_pass(p_d3d8_dev_t *dev) {
    if (!dev || !dev->draw || !dev->draw->pass_open) return;
    p_d3d8_ctx_t *c = dev->ctx;
    if (dev->bind) p_d3d8_bind_end_pass(dev->bind);
    (void)c->frame.emit_end_pass(c->anvil, c->enc);
    dev->draw->pass_open = 0u;
}

void p_d3d8_draw_flush_pass(p_d3d8_dev_t *dev) {
    if (!dev || !dev->draw) return;
    p_d3d8_ctx_t      *c  = dev->ctx;
    p_d3d8_draw_ctx_t *dc = dev->draw;
    if (dc->pass_open) {
        draw_close_pass(dev);
    }
    if (dc->anvil_stream && c->frame.stream_has_pending_clears &&
        c->frame.stream_has_pending_clears(dc->anvil_stream) && c->frame.stream_flush_clears) {
        uint32_t bb_aslot = 0u;
        p_d3d8_tex_desc_t bb_d;
        if (dev->bb_tex_handle &&
            p_d3d8_res_get_tex_meta(dev->res, dev->bb_tex_handle, &bb_d, nullptr, &bb_aslot) &&
            bb_d.sample_count > 1u && draw_stream_has_slot_clear(c, dc->anvil_stream, bb_aslot)) {
            dc->resolve_dirty = 1u;
        }
        p_d3d8_enc_ensure_open(dev);
        c->frame.stream_flush_clears(dc->anvil_stream, c->enc);
    }
}

static int draw_ensure_pass(p_d3d8_dev_t *dev, uint32_t rt_h, uint32_t ds_h) {
    p_d3d8_draw_ctx_t *dc = dev->draw;
    if (dc->pass_open) {
        if (dc->pass_rt_h == rt_h && dc->pass_ds_h == ds_h) return P_D3D8_OK;
        draw_close_pass(dev);
    }
    return draw_open_pass(dev, rt_h, ds_h);
}

/* ============================================================================
 * GPU P8 / A8P8 Palette Expansion Pass (engine_palette_fs)
 * ============================================================================ */
static bs_tex_id expand_palettized_tex(p_d3d8_dev_t *dev, uint32_t tex_h,
                                       const p_d3d8_tex_desc_t *td, uint32_t d3d_fmt) {
    p_d3d8_ctx_t      *c  = dev->ctx;
    p_d3d8_draw_ctx_t *dc = dev->draw;
    p_d3d8_pal_entry_t pal[P_D3D8_PALETTE_ENTRIES];
    uint64_t pal_ver = 0ull;
    (void)p_d3d8_res_get_cur_palette(dev->res, pal, &pal_ver);
    uint64_t tex_ver    = p_d3d8_res_get_tex_ver(dev->res, tex_h);
    uint32_t alpha_mode = (d3d_fmt == P_D3D8_FMT_A8P8) ? 2u : 1u;
    uint32_t mips       = td->mip_levels ? td->mip_levels : 1u;

    int slot = -1;
    for (uint32_t i = 0u; i < D3D8_PAL_CACHE_SLOTS; i++) {
        if (dc->pal_cache[i].tex_handle == tex_h && BS_TEX_ID_IS_VALID(dc->pal_cache[i].expanded_tex)) {
            if (dc->pal_cache[i].tex_ver == tex_ver && dc->pal_cache[i].pal_ver == pal_ver &&
                dc->pal_cache[i].alpha_mode == alpha_mode &&
                dc->pal_cache[i].width == td->width && dc->pal_cache[i].height == td->height) {
                return dc->pal_cache[i].expanded_tex;
            }
            slot = (int)i;
            break;
        }
        if (slot < 0 && dc->pal_cache[i].tex_handle == 0u) slot = (int)i;
    }
    if (slot < 0) {
        slot = (int)(dc->pal_rr++ % D3D8_PAL_CACHE_SLOTS);
    }

    d3d8_pal_cache_ent_t *e = &dc->pal_cache[slot];
    uint64_t ser = p_d3d8_retire_serial(c) + (dev->enc_open ? 1ull : 0ull);
    if (!BS_TEX_ID_IS_VALID(e->expanded_tex) || e->width != td->width || e->height != td->height || e->mips != mips) {
        if (BS_TEX_ID_IS_VALID(e->expanded_tex)) {
            c->res_svc->vt->destroy_tex(c->res_svc->res, e->expanded_tex, ser);
        }
        bs_core_texture_desc_t nd;
        (void)bs_mem_zero(c->host_mem, &nd, sizeof(nd));
        nd.width        = td->width;
        nd.height       = td->height;
        nd.pixel_format = BS_CORE_FMT_BGRA8_UNORM;
        nd.mip_levels   = mips;
        nd.sample_count = 1u;
        nd.usage_flags  = 1u | 2u | (1u << 16); /* ShaderRead | RT | 2D */
        e->expanded_tex = c->res_svc->vt->create_tex(c->res_svc->res, &nd);
        if (!BS_TEX_ID_IS_VALID(e->expanded_tex)) return p_d3d8_res_get_dummy_2d(dev->res);
    }

    p_d3d8_draw_flush_pass(dev);
    p_d3d8_enc_ensure_open(dev);

    p_d3d8_pso_key_t pk;
    (void)bs_mem_zero(c->host_mem, &pk, sizeof(pk));
    pk.kind             = P_D3D8_PIPE_PALETTE;
    pk.color_mtl_fmt    = BS_CORE_FMT_BGRA8_UNORM;
    pk.sample_count     = 1u;
    pk.color_write_mask = 0xFu;
    bs_pso_id pid       = p_d3d8_pipe_get_pso(dev->pipes, &pk);
    if (!BS_PSO_ID_IS_VALID(pid)) return e->expanded_tex;

    float     uv_rect[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
    bs_buf_id uv_buf     = { 0ull };
    uint32_t  uv_off     = 0u;
    if (!p_d3d8_bind_alloc_upload(dev->bind, uv_rect, sizeof(uv_rect), &uv_buf, &uv_off)) {
        return e->expanded_tex;
    }

    p_d3d8_palette_expand_u_t pu;
    (void)bs_mem_zero(c->host_mem, &pu, sizeof(pu));
    pu.alpha_mode = alpha_mode;
    for (uint32_t k = 0u; k < P_D3D8_PALETTE_ENTRIES; k++) {
        pu.entries[k] = (uint32_t)pal[k].r | ((uint32_t)pal[k].g << 8) |
                        ((uint32_t)pal[k].b << 16) | ((uint32_t)pal[k].flags << 24);
    }
    bs_tex_id src_tid = p_d3d8_res_get_gpu_tex(dev->res, tex_h);

    for (uint32_t m = 0u; m < mips; m++) {
        uint32_t  mw = mip_dim(td->width, m), mh = mip_dim(td->height, m);
        pu.level        = m;
        bs_buf_id pu_buf = { 0ull };
        uint32_t  pu_off = 0u;
        if (!p_d3d8_bind_alloc_upload(dev->bind, &pu, sizeof(pu), &pu_buf, &pu_off)) break;

        bs_core_pass_desc_t pd;
        bs_anvil_pass_ids_t ids;
        (void)bs_mem_zero(c->host_mem, &pd, sizeof(pd));
        (void)bs_mem_zero(c->host_mem, &ids, sizeof(ids));
        ids.color_id        = e->expanded_tex;
        ids.color_requested = 1u;
        pd.load_action      = BS_CORE_LOAD_DONT_CARE;
        pd.store_action     = BS_CORE_STORE_STORE;
        pd.flags            = m & 0xFu;
        if (c->frame.emit_begin_pass(c->anvil, c->enc, &pd, nullptr, &ids) != BS_ANVIL_OK) break;

        bs_core_cmd_set_pso_ids_t ps;
        (void)bs_mem_zero(c->host_mem, &ps, sizeof(ps));
        ps.pso_id = pid; ps.diag_slot = 1u;
        c->frame.enc_set_pso(c->enc, &ps);

        bs_core_viewport_scissor_t vs;
        (void)bs_mem_zero(c->host_mem, &vs, sizeof(vs));
        vs.vp_w = (float)mw; vs.vp_h = (float)mh; vs.vp_zfar = 1.0f;
        vs.sc_w = mw; vs.sc_h = mh;
        vs.cull_mode = BS_CORE_CULL_NONE; vs.winding = BS_CORE_WINDING_CW;
        c->frame.enc_set_viewport_scissor(c->enc, &vs);

        bind_arg_buf(c, 0u, uv_buf, uv_off);
        bind_arg_buf(c, P_D3D8_SLOT_FS_UTIL, pu_buf, pu_off);
        bind_arg_tex(c, 0u, src_tid);

        bs_core_draw_t dr = { BS_CORE_PRIM_TRIANGLE, 0u, 3u, 1u, 0u, 0u };
        c->frame.enc_draw(c->enc, &dr);
        (void)c->frame.emit_end_pass(c->anvil, c->enc);
    }
    (void)c->frame.emit_barrier(c->anvil, c->enc);

    e->tex_handle = tex_h;
    e->tex_ver    = tex_ver;
    e->pal_ver    = pal_ver;
    e->alpha_mode = alpha_mode;
    e->width      = td->width;
    e->height     = td->height;
    e->mips       = mips;
    return e->expanded_tex;
}

/* ============================================================================
 * GPU Triangle-Fan Expansion via Smelter BS_SMELTER_UTIL_FAN_IB
 * ============================================================================ */
static int expand_fan_gpu(p_d3d8_dev_t *dev, uint32_t prim_count, int is_indexed,
                          bs_buf_id src_ib, uint32_t src_off, int ib_is_u32, uint32_t start_vtx) {
    p_d3d8_ctx_t      *c  = dev->ctx;
    p_d3d8_draw_ctx_t *dc = dev->draw;
    uint32_t dst_bytes    = prim_count * 3u * (uint32_t)sizeof(uint32_t);
    if (dst_bytes > dc->fan_ib_cap) {
        bs_buf_id nb = c->res_svc->vt->create_buf(c->res_svc->res, dst_bytes, nullptr, 0u);
        if (!BS_BUF_ID_IS_VALID(nb)) return P_D3D8_ERR_NOMEM;
        c->res_svc->vt->destroy_buf(c->res_svc->res, dc->fan_ib_buf, p_d3d8_retire_serial(c) + 1ull);
        dc->fan_ib_buf = nb;
        dc->fan_ib_cap = dst_bytes;
    }

    uint32_t pc[4] = {
        prim_count + 2u,
        is_indexed ? (ib_is_u32 ? 3u : 2u) : 0u,
        is_indexed ? src_off : start_vtx,
        0u, /* no prim restart, topo 0 -> TRIANGLE_FAN */
    };
    bs_buf_id pc_buf = { 0ull };
    uint32_t  pc_off = 0u;
    if (!p_d3d8_bind_alloc_upload(dev->bind, pc, sizeof(pc), &pc_buf, &pc_off)) {
        return P_D3D8_ERR_NOMEM;
    }

    p_d3d8_draw_flush_pass(dev);
    p_d3d8_enc_ensure_open(dev);

    bind_arg_buf(c, 0u, is_indexed ? src_ib : p_d3d8_bind_zero_buf(dev->bind), 0u);
    bind_arg_buf(c, 2u, dc->fan_ib_buf, 0u);
    bind_arg_buf(c, 3u, pc_buf, pc_off);

    bs_core_dispatch_t dp;
    (void)bs_mem_zero(c->host_mem, &dp, sizeof(dp));
    dp.tg_x  = (prim_count + 63u) / 64u;
    dp.tg_y  = 1u;
    dp.tg_z  = 1u;
    dp.tpg_x = 64u;
    dp.tpg_y = 1u;
    dp.tpg_z = 1u;
    c->frame.enc_dispatch(c->enc, p_d3d8_pipe_get_fan_cpso(dev->pipes), 0u, &dp);
    (void)c->frame.emit_barrier(c->anvil, c->enc);
    return P_D3D8_OK;
}

/* ============================================================================
 * Unified Draw Executor (FFP, vs.1.x, ps.1.x, UP, Patches, Lines, Fans)
 * ============================================================================ */
static int draw_execute(p_d3d8_dev_t *dev, p_d3d8_packed_draw_t *pd, uint32_t prim_type,
                        uint32_t prim_count, uint32_t start_vtx, int is_indexed,
                        bs_buf_id ib_buf, uint32_t ib_byte_off, int ib_is_u32, int32_t base_vtx,
                        bs_buf_id up_vb_buf, uint32_t up_vb_off) {
    p_d3d8_ctx_t      *c  = dev->ctx;
    p_d3d8_draw_ctx_t *dc = dev->draw;
    if (prim_count == 0u) return P_D3D8_OK;

    /* D3DFILL_POINT converts triangle topologies into point lists */
    if (pd->fill_mode == 1u) {
        if (prim_type == P_D3D8_PT_TRIANGLELIST) {
            prim_count *= 3u;
            prim_type   = P_D3D8_PT_POINTLIST;
        } else if (prim_type == P_D3D8_PT_TRIANGLESTRIP || prim_type == P_D3D8_PT_TRIANGLEFAN) {
            prim_count += 2u;
            prim_type   = P_D3D8_PT_POINTLIST;
        }
    }

    /* GPU-resident TRIANGLEFAN expansion via Smelter compute kernel */
    if (prim_type == P_D3D8_PT_TRIANGLEFAN) {
        int rc = expand_fan_gpu(dev, prim_count, is_indexed, ib_buf, ib_byte_off, ib_is_u32, start_vtx);
        if (rc != P_D3D8_OK) return rc;
        prim_type   = P_D3D8_PT_TRIANGLELIST;
        is_indexed  = 1;
        ib_buf      = dc->fan_ib_buf;
        ib_byte_off = 0u;
        ib_is_u32   = 1;
        start_vtx   = 0u;
    }

    /* Resolve & expand any palettized stage textures BEFORE opening the draw pass */
    bs_tex_id stage_tids[P_D3D8_MAX_STAGES];
    for (uint32_t i = 0u; i < P_D3D8_MAX_STAGES; i++) {
        stage_tids[i].raw = 0ull;
        if (pd->tex_handles[i] == 0u) continue;
        p_d3d8_tex_desc_t td;
        const p_d3d8_fmt_info_t *fi = nullptr;
        if (p_d3d8_res_get_tex_meta(dev->res, pd->tex_handles[i], &td, &fi, nullptr)) {
            if (fi && (fi->flags & P_D3D8_FMT_FLAG_PALETTE) != 0u) {
                stage_tids[i] = expand_palettized_tex(dev, pd->tex_handles[i], &td, td.format);
            } else {
                stage_tids[i] = p_d3d8_res_get_view_tex(dev->res, pd->tex_handles[i]);
            }
        }
    }

    /* Upload uniform blocks into Tongs per-stream UMA ring */
    bs_buf_id zero_buf    = p_d3d8_bind_zero_buf(dev->bind);
    bs_buf_id vs_u_buf    = { 0ull }, fs_u_buf = { 0ull }, vs_c_buf = zero_buf;
    bs_buf_id ps_c_buf    = zero_buf, pal_buf  = zero_buf, ld_buf   = zero_buf;
    uint32_t  vs_u_off    = 0u, fs_u_off = 0u, vs_c_off = 0u, ps_c_off = 0u, pal_off = 0u, ld_off = 0u;
    if (!p_d3d8_bind_alloc_upload(dev->bind, &pd->vs_u, (uint32_t)sizeof(pd->vs_u), &vs_u_buf, &vs_u_off) ||
        !p_d3d8_bind_alloc_upload(dev->bind, &pd->fs_u, (uint32_t)sizeof(pd->fs_u), &fs_u_buf, &fs_u_off)) {
        return P_D3D8_ERR_NOMEM;
    }
    bs_buf_id vs_prog_buf = { 0ull }, ps_prog_buf = { 0ull };
    if (pd->vs_is_prog) {
        vs_prog_buf = p_d3d8_shader_get_vs_buf(dev->shaders, pd->vs_handle);
        if (!BS_BUF_ID_IS_VALID(vs_prog_buf)) return P_D3D8_ERR_INVALID;
        float vsc[P_D3D8_MAX_VS_CONSTS * 4u];
        p_d3d8_state_get_vs_consts(dev->state, vsc);
        if (!p_d3d8_bind_alloc_upload(dev->bind, vsc, (uint32_t)sizeof(vsc), &vs_c_buf, &vs_c_off)) {
            return P_D3D8_ERR_NOMEM;
        }
    }
    if (pd->ps_is_prog) {
        ps_prog_buf = p_d3d8_shader_get_ps_buf(dev->shaders, pd->ps_handle);
        if (!BS_BUF_ID_IS_VALID(ps_prog_buf)) return P_D3D8_ERR_INVALID;
        float psc[P_D3D8_MAX_PS_CONSTS * 4u];
        p_d3d8_state_get_ps_consts(dev, pd->ps_handle, psc);
        if (!p_d3d8_bind_alloc_upload(dev->bind, psc, (uint32_t)sizeof(psc), &ps_c_buf, &ps_c_off)) {
            return P_D3D8_ERR_NOMEM;
        }
    }
    if (pd->blend_mat_cnt > 0u) {
        uint32_t bbytes = pd->blend_mat_cnt * (uint32_t)sizeof(p_d3d8_blend_mat_t);
        p_d3d8_blend_mat_t *bm = (p_d3d8_blend_mat_t *)bs_mem_host_alloc(c->host_mem, bbytes, 16u);
        if (!bm) return P_D3D8_ERR_NOMEM;
        (void)p_d3d8_state_build_blend_palette(dev->state, pd->blend_mat_cnt, bm);
        int ok = p_d3d8_bind_alloc_upload(dev->bind, bm, bbytes, &pal_buf, &pal_off);
        bs_mem_host_free(c->host_mem, bm);
        if (!ok) return P_D3D8_ERR_NOMEM;
    }
    if (pd->pso_key.line_extend) {
        uint32_t lflags = (is_indexed ? 1u : 0u) | (ib_is_u32 ? 2u : 0u) |
                          (prim_type == P_D3D8_PT_LINESTRIP ? 4u : 0u);
        uint32_t first  = is_indexed ? (ib_byte_off / (ib_is_u32 ? 4u : 2u)) : start_vtx;
        uint32_t ld[4]  = { first, (uint32_t)base_vtx, lflags, prim_count * 2u };
        if (!p_d3d8_bind_alloc_upload(dev->bind, ld, sizeof(ld), &ld_buf, &ld_off)) {
            return P_D3D8_ERR_NOMEM;
        }
    }

    /* Guarantee Tongs ring headroom for the 55-slot Tier-2 ArgBuf before opening pass */
    p_d3d8_bind_ensure_space(dev->bind, 1024u);

    /* Lookup pipelines & sampler states */
    bs_pso_id pid = p_d3d8_pipe_get_pso(dev->pipes, &pd->pso_key);
    bs_ds_id  dsid = p_d3d8_pipe_get_ds(dev->pipes, &pd->ds_key);
    if (!BS_PSO_ID_IS_VALID(pid) || !BS_DS_ID_IS_VALID(dsid)) return P_D3D8_ERR_GPU;

    bs_smp_id smps[P_D3D8_MAX_STAGES];
    for (uint32_t i = 0u; i < P_D3D8_MAX_STAGES; i++) {
        smps[i] = p_d3d8_pipe_get_smp(dev->pipes, &pd->smp_keys[i]);
        if (!BS_SMP_ID_IS_VALID(smps[i])) smps[i] = p_d3d8_res_get_dummy_smp(dev->res);
    }

    int rc = draw_ensure_pass(dev, pd->rt_handle, pd->ds_handle);
    if (rc != P_D3D8_OK) return rc;

    bs_core_cmd_set_pso_ids_t ps;
    (void)bs_mem_zero(c->host_mem, &ps, sizeof(ps));
    ps.pso_id = pid; ps.diag_slot = 1u;
    c->frame.enc_set_pso(c->enc, &ps);

    bs_core_cmd_set_ds_ids_t ds;
    (void)bs_mem_zero(c->host_mem, &ds, sizeof(ds));
    ds.ds_id = dsid; ds.stencil_ref = pd->stencil_ref; ds.diag_slot = 1u;
    c->frame.enc_set_ds(c->enc, &ds);

    p_d3d8_tex_desc_t rt_d;
    (void)p_d3d8_res_get_tex_meta(dev->res, pd->rt_handle, &rt_d, nullptr, nullptr);
    uint32_t sx = (pd->vp.x < rt_d.width)  ? pd->vp.x : 0u;
    uint32_t sy = (pd->vp.y < rt_d.height) ? pd->vp.y : 0u;
    uint32_t sw = (pd->vp.x + pd->vp.width  <= rt_d.width)  ? pd->vp.width  : (rt_d.width - sx);
    uint32_t sh = (pd->vp.y + pd->vp.height <= rt_d.height) ? pd->vp.height : (rt_d.height - sy);
    if (sw == 0u || sh == 0u) return P_D3D8_OK;

    bs_core_viewport_scissor_t vs;
    (void)bs_mem_zero(c->host_mem, &vs, sizeof(vs));
    vs.vp_x = (float)pd->vp.x;     vs.vp_y = (float)pd->vp.y;
    vs.vp_w = (float)pd->vp.width; vs.vp_h = (float)pd->vp.height;
    vs.vp_znear = pd->vp.min_z;    vs.vp_zfar = pd->vp.max_z;
    vs.sc_x = sx; vs.sc_y = sy; vs.sc_w = sw; vs.sc_h = sh;
    vs.cull_mode = pd->cull_mode;
    vs.winding   = BS_CORE_WINDING_CW;
    c->frame.enc_set_viewport_scissor(c->enc, &vs);

    bs_core_raster_state_t rs;
    (void)bs_mem_zero(c->host_mem, &rs, sizeof(rs));
    rs.mask            = BS_CORE_RASTER_FILL_MODE_BIT;
    rs.fill_mode_lines = (pd->fill_mode == 2u) ? 1u : 0u;
    c->frame.enc_set_raster_state(c->enc, &rs);

    /* Pack & bind Tongs Tier-2 D3D8 Draw Argument Buffer at P_D3D8_SLOT_DRAW_ARGBUF (29u) */
    p_d3d8_draw_bind_desc_t bd;
    (void)bs_mem_zero(c->host_mem, &bd, sizeof(bd));
    bd.vs_u_buf      = vs_u_buf;
    bd.vs_u_off      = vs_u_off;
    bd.fs_u_buf      = fs_u_buf;
    bd.fs_u_off      = fs_u_off;
    bd.vs_c_buf      = pd->vs_is_prog ? vs_c_buf : zero_buf;
    bd.vs_c_off      = pd->vs_is_prog ? vs_c_off : 0u;
    bd.ps_c_buf      = pd->ps_is_prog ? ps_c_buf : zero_buf;
    bd.ps_c_off      = pd->ps_is_prog ? ps_c_off : 0u;
    bd.pal_buf       = pd->blend_mat_cnt ? pal_buf : zero_buf;
    bd.pal_off       = pd->blend_mat_cnt ? pal_off : 0u;
    bd.line_draw_buf = pd->pso_key.line_extend ? ld_buf : zero_buf;
    bd.line_draw_off = pd->pso_key.line_extend ? ld_off : 0u;
    bd.line_idx_buf  = (pd->pso_key.line_extend && is_indexed) ? ib_buf : zero_buf;
    bd.line_idx_off  = 0u;

    for (uint32_t s = 0u; s < P_D3D8_MAX_STREAMS; s++) {
        if (s == 0u && BS_BUF_ID_IS_VALID(up_vb_buf)) {
            bd.stream_bufs[0] = up_vb_buf;
            bd.stream_offs[0] = up_vb_off;
        } else {
            bs_buf_id vb = pd->stream_vbs[s] ? p_d3d8_res_get_gpu_buf(dev->res, pd->stream_vbs[s]) : zero_buf;
            bd.stream_bufs[s] = BS_BUF_ID_IS_VALID(vb) ? vb : zero_buf;
            bd.stream_offs[s] = 0u;
        }
    }

    bs_tex_id d2d   = p_d3d8_res_get_dummy_2d(dev->res);
    bs_tex_id dcube = p_d3d8_res_get_dummy_cube(dev->res);
    bs_tex_id d3d   = p_d3d8_res_get_dummy_3d(dev->res);
    for (uint32_t i = 0u; i < P_D3D8_MAX_STAGES; i++) {
        bs_tex_id t = stage_tids[i];
        uint8_t   k = BS_TEX_ID_IS_VALID(t) ? pd->tex_kinds[i] : 0u;
        bd.tex_2d[i]    = (k == 1u) ? t : d2d;
        bd.tex_cube[i]  = (k == 2u) ? t : dcube;
        bd.tex_cover[i] = d2d;
        bd.tex_3d[i]    = (k == 3u) ? t : d3d;
        bd.smps[i]      = smps[i];
    }
    if (!p_d3d8_bind_pack_draw(dev->bind, c->enc, &bd, nullptr)) return P_D3D8_ERR_NOMEM;

    /* Temporary flat binds for legacy p_d3d8_ffp.metal (retired in Kind 4A Smelter cutover) */
    for (uint32_t s = 0u; s < P_D3D8_MAX_STREAMS; s++) {
        bind_arg_buf(c, P_D3D8_SLOT_VS_STREAM0 + s, bd.stream_bufs[s], bd.stream_offs[s]);
    }
    bind_arg_buf(c, P_D3D8_SLOT_VS_UNIFORMS, bd.vs_u_buf, bd.vs_u_off);
    bind_arg_buf(c, P_D3D8_SLOT_FS_UNIFORMS, bd.fs_u_buf, bd.fs_u_off);
    if (pd->vs_is_prog) {
        bind_arg_buf(c, P_D3D8_SLOT_VS_CONSTS, bd.vs_c_buf, bd.vs_c_off);
        bind_arg_buf(c, P_D3D8_SLOT_VS_PROGRAM, vs_prog_buf, 0u);
    } else {
        bind_arg_buf(c, P_D3D8_SLOT_VS_PALETTE, bd.pal_buf, bd.pal_off);
    }
    if (pd->ps_is_prog) {
        bind_arg_buf(c, P_D3D8_SLOT_FS_CONSTS, bd.ps_c_buf, bd.ps_c_off);
        bind_arg_buf(c, P_D3D8_SLOT_FS_PROGRAM, ps_prog_buf, 0u);
    }
    if (pd->pso_key.line_extend) {
        bind_arg_buf(c, P_D3D8_SLOT_VS_LINE_DRAW, bd.line_draw_buf, bd.line_draw_off);
        bind_arg_buf(c, P_D3D8_SLOT_VS_LINE_IDX, bd.line_idx_buf, 0u);
    }
    for (uint32_t i = 0u; i < P_D3D8_MAX_STAGES; i++) {
        bind_arg_tex(c, P_D3D8_SLOT_TEX_2D_BASE + i,    bd.tex_2d[i]);
        bind_arg_tex(c, P_D3D8_SLOT_TEX_CUBE_BASE + i,  bd.tex_cube[i]);
        bind_arg_tex(c, P_D3D8_SLOT_TEX_COVER_BASE + i, bd.tex_cover[i]);
        bind_arg_tex(c, P_D3D8_SLOT_TEX_3D_BASE + i,    bd.tex_3d[i]);
        bind_arg_smp(c, P_D3D8_SLOT_SMP_BASE + i,       bd.smps[i]);
    }

    if (dc->anvil_stream && c->frame.stream_note_pso_draw) {
        c->frame.stream_note_pso_draw(dc->anvil_stream, pid, prim_count);
    }

    if (pd->pso_key.line_extend) {
        bs_core_draw_t dr = { BS_CORE_PRIM_LINE, 0u, prim_count * 2u, 1u, 0u, 0u };
        c->frame.enc_draw(c->enc, &dr);
    } else if (is_indexed) {
        bs_core_draw_indexed_t di;
        (void)bs_mem_zero(c->host_mem, &di, sizeof(di));
        di.prim_type      = d3d_to_core_prim(prim_type);
        di.index_count    = prim_vertex_count(prim_type, prim_count);
        di.index_type     = ib_is_u32 ? BS_CORE_INDEX_U32 : BS_CORE_INDEX_U16;
        di.ib_byte_offset = ib_byte_off;
        di.instance_count = 1u;
        di.base_vertex    = base_vtx;
        c->frame.enc_draw_indexed(c->enc, ib_buf, &di);
    } else {
        bs_core_draw_t dr;
        (void)bs_mem_zero(c->host_mem, &dr, sizeof(dr));
        dr.prim_type      = d3d_to_core_prim(prim_type);
        dr.vertex_start   = start_vtx;
        dr.vertex_count   = prim_vertex_count(prim_type, prim_count);
        dr.instance_count = 1u;
        c->frame.enc_draw(c->enc, &dr);
    }
    return P_D3D8_OK;
}

static int draw_tess_mesh(p_d3d8_dev_t *dev, const p_d3d8_tess_mesh_t *mesh) {
    if (!mesh || mesh->vtx_count == 0u || mesh->idx_count < 3u) return P_D3D8_ERR_INVALID;
    p_d3d8_packed_draw_t pd;
    if (p_d3d8_state_pack_draw(dev, P_D3D8_PT_TRIANGLELIST, mesh->stride, &pd) != P_D3D8_OK) {
        return P_D3D8_ERR_INVALID;
    }
    /* Override layout with the tessellator's float4 stream-0 layout */
    pd.layout = mesh->layout;
    for (uint32_t r = 0u; r < P_D3D8_VTX_NUM_REGS; r++) {
        pd.vs_u.element[r].v[0] = mesh->layout.reg[r].present ? 1u : 0u;
        pd.vs_u.element[r].v[1] = 0u;
        pd.vs_u.element[r].v[2] = mesh->layout.reg[r].offset;
        pd.vs_u.element[r].v[3] = mesh->layout.reg[r].fmt;
    }
    pd.vs_u.stride[0].v[0] = mesh->stride;

    bs_buf_id vb_buf = { 0ull }, ib_buf = { 0ull };
    uint32_t  vb_off = 0u, ib_off = 0u;
    if (!p_d3d8_bind_alloc_upload(dev->bind, mesh->vtx_data, mesh->vtx_count * mesh->stride,
                                  &vb_buf, &vb_off) ||
        !p_d3d8_bind_alloc_upload(dev->bind, mesh->idx_data,
                                  mesh->idx_count * (uint32_t)sizeof(uint32_t), &ib_buf, &ib_off)) {
        return P_D3D8_ERR_NOMEM;
    }
    return draw_execute(dev, &pd, P_D3D8_PT_TRIANGLELIST, mesh->idx_count / 3u, 0u,
                        1, ib_buf, ib_off, 1, 0, vb_buf, vb_off);
}

static int npatch_active(const p_d3d8_dev_t *dev, uint32_t prim_type, int pretransformed) {
    if (pretransformed) return 0;
    if (prim_type != P_D3D8_PT_TRIANGLELIST && prim_type != P_D3D8_PT_TRIANGLESTRIP &&
        prim_type != P_D3D8_PT_TRIANGLEFAN) {
        return 0;
    }
    uint32_t bits = p_d3d8_state_get_rs_raw(dev->state, 164u); /* RS_PATCHSEGMENTS */
    union { uint32_t u; float f; } v = { .u = bits };
    return (v.f > 1.0f) ? 1 : 0;
}

/* ============================================================================
 * Public Service Callbacks: Scene, Clear, Draws, Patches, Reset & Present
 * ============================================================================ */
int p_d3d8_svc_begin_scene(p_d3d8_dev_t *dev) {
    if (!dev || !dev->draw || dev->draw->in_scene) return P_D3D8_ERR_INVALID;
    dev->draw->in_scene = 1u;
    return P_D3D8_OK;
}

int p_d3d8_svc_end_scene(p_d3d8_dev_t *dev) {
    if (!dev || !dev->draw || !dev->draw->in_scene) return P_D3D8_ERR_INVALID;
    dev->draw->in_scene = 0u;
    return P_D3D8_OK;
}

int p_d3d8_svc_clear(p_d3d8_dev_t *dev, uint32_t rect_count, const p_d3d8_rect_t *rects,
                     uint32_t flags, uint32_t argb_color, float z, uint32_t stencil) {
    if (!dev || !dev->draw || !dev->state) return P_D3D8_ERR_INVALID;
    if (rect_count > 0u && !rects) return P_D3D8_ERR_INVALID;
    if (flags == 0u) return P_D3D8_OK;

    uint32_t rt_h = 0u, ds_h = 0u;
    p_d3d8_state_get_targets(dev->state, &rt_h, &ds_h);
    p_d3d8_tex_desc_t rt_d, ds_d;
    const p_d3d8_fmt_info_t *rt_f = nullptr, *ds_f = nullptr;
    uint32_t rt_aslot = 0u, ds_aslot = 0u;
    if (!rt_h || !p_d3d8_res_get_tex_meta(dev->res, rt_h, &rt_d, &rt_f, &rt_aslot)) {
        return P_D3D8_ERR_INVALID;
    }
    int has_ds = (ds_h != 0u && p_d3d8_res_get_tex_meta(dev->res, ds_h, &ds_d, &ds_f, &ds_aslot));
    int has_st = (has_ds && (ds_f->flags & P_D3D8_FMT_FLAG_STENCIL) != 0u);
    if (((flags & P_D3D8_CLEAR_ZBUFFER) && !has_ds) || ((flags & P_D3D8_CLEAR_STENCIL) && !has_st)) {
        return P_D3D8_ERR_INVALID;
    }

    p_d3d8_viewport_t vp;
    (void)p_d3d8_svc_get_viewport(dev, &vp);
    int32_t vx0 = (int32_t)vp.x, vy0 = (int32_t)vp.y;
    int32_t vx1 = (int32_t)(vp.x + vp.width), vy1 = (int32_t)(vp.y + vp.height);
    if (vx1 > (int32_t)rt_d.width)  vx1 = (int32_t)rt_d.width;
    if (vy1 > (int32_t)rt_d.height) vy1 = (int32_t)rt_d.height;
    if (vx0 >= vx1 || vy0 >= vy1) return P_D3D8_OK;

    float rgba[4];
    unpack_argb(argb_color, rgba);
    p_d3d8_draw_ctx_t *dc = dev->draw;
    p_d3d8_ctx_t      *c  = dev->ctx;

    /* Fast path: full-RT clear folds into Anvil stream deferred hardware BS_CORE_LOAD_CLEAR */
    int is_full = 0;
    if (rect_count == 0u && vx0 == 0 && vy0 == 0 && vx1 == (int32_t)rt_d.width && vy1 == (int32_t)rt_d.height) {
        is_full = 1;
    } else if (rect_count == 1u) {
        int32_t x0 = (rects[0].left > vx0) ? rects[0].left : vx0;
        int32_t y0 = (rects[0].top > vy0) ? rects[0].top : vy0;
        int32_t x1 = (rects[0].right < vx1) ? rects[0].right : vx1;
        int32_t y1 = (rects[0].bottom < vy1) ? rects[0].bottom : vy1;
        if (x0 == 0 && y0 == 0 && x1 == (int32_t)rt_d.width && y1 == (int32_t)rt_d.height) is_full = 1;
    }
    int can_defer = is_full && !dc->pass_open && dc->anvil_stream &&
                    (((flags & P_D3D8_CLEAR_TARGET) == 0u) || rt_aslot != 0u) &&
                    (((flags & (P_D3D8_CLEAR_ZBUFFER | P_D3D8_CLEAR_STENCIL)) == 0u) || ds_aslot != 0u);
    if (can_defer) {
        uint32_t want_c  = (flags & P_D3D8_CLEAR_TARGET) ? 1u : 0u;
        int      want_ds = (flags & (P_D3D8_CLEAR_ZBUFFER | P_D3D8_CLEAR_STENCIL)) ? 1 : 0;
        if (c->frame.stream_can_defer_clear &&
            !c->frame.stream_can_defer_clear(dc->anvil_stream, want_c, want_ds, ds_aslot)) {
            p_d3d8_enc_ensure_open(dev);
        }
        if (want_c && c->frame.stream_defer_clear) {
            bs_tex_id rt_tid = p_d3d8_res_get_gpu_tex(dev->res, rt_h);
            c->frame.stream_defer_clear(dc->anvil_stream, c->enc, rt_aslot, 1u, rt_tid, rgba);
        }
        if (want_ds) {
            bs_tex_id ds_tid = p_d3d8_res_get_gpu_tex(dev->res, ds_h);
            int want_z = (flags & P_D3D8_CLEAR_ZBUFFER) != 0u;
            int want_s = (flags & P_D3D8_CLEAR_STENCIL) != 0u;
            if (want_z && want_s && c->frame.stream_defer_depth_clear) {
                uint32_t sp = BS_CORE_DS_LOAD_STENCIL_VALID | (BS_CORE_LOAD_CLEAR << 4) |
                              ((stencil & 0xFFu) << 16) | BS_CORE_STORE_STORE;
                c->frame.stream_defer_depth_clear(dc->anvil_stream, c->enc, ds_aslot, 1u, ds_tid, z, sp);
            } else if (want_z && c->frame.stream_defer_depth_clear) {
                uint32_t sp = has_st ? (BS_CORE_DS_LOAD_STENCIL_VALID | (BS_CORE_LOAD_LOAD << 4) |
                                        BS_CORE_STORE_STORE)
                                     : 0u;
                uint32_t pds = 0u;
                if (has_st && c->frame.stream_pending_depth_info &&
                    c->frame.stream_pending_depth_info(dc->anvil_stream, &pds) != 0 &&
                    pds == ds_aslot && c->frame.stream_consume_depth_clear) {
                    uint32_t prev_sp = 0u;
                    (void)c->frame.stream_consume_depth_clear(dc->anvil_stream, ds_aslot, nullptr, &prev_sp);
                    if (prev_sp & BS_CORE_DS_LOAD_STENCIL_VALID) sp = prev_sp;
                }
                c->frame.stream_defer_depth_clear(dc->anvil_stream, c->enc, ds_aslot, 1u, ds_tid, z, sp);
            } else if (want_s && c->frame.stream_defer_stencil_clear) {
                uint32_t sp = BS_CORE_DS_LOAD_STENCIL_VALID | (BS_CORE_LOAD_CLEAR << 4) |
                              ((stencil & 0xFFu) << 16) | BS_CORE_STORE_STORE;
                c->frame.stream_defer_stencil_clear(dc->anvil_stream, c->enc, ds_aslot, 1u, ds_tid, sp);
            }
        }
        return P_D3D8_OK;
    }

    /* Sub-rect or mid-pass clear via Smelter BS_SMELTER_UTIL_CLEAR fullscreen tri + scissor */
    float     pc[8]  = { rgba[0], rgba[1], rgba[2], rgba[3], z, 0.0f, 0.0f, 0.0f };
    bs_buf_id pc_buf = { 0ull };
    uint32_t  pc_off = 0u;
    if (!p_d3d8_bind_alloc_upload(dev->bind, pc, sizeof(pc), &pc_buf, &pc_off)) {
        return P_D3D8_ERR_NOMEM;
    }

    int rc = draw_ensure_pass(dev, rt_h, ds_h);
    if (rc != P_D3D8_OK) return rc;

    p_d3d8_pso_key_t pk;
    (void)bs_mem_zero(c->host_mem, &pk, sizeof(pk));
    pk.kind             = P_D3D8_PIPE_SMELTER_CLEAR;
    pk.color_mtl_fmt    = rt_f->mtl_fmt;
    pk.depth_mtl_fmt    = has_ds ? ds_f->mtl_fmt : 0u;
    pk.sample_count     = rt_d.sample_count ? (uint8_t)rt_d.sample_count : 1u;
    pk.color_write_mask = (flags & P_D3D8_CLEAR_TARGET) ? 0xFu : 0u;
    bs_pso_id pid       = p_d3d8_pipe_get_pso(dev->pipes, &pk);

    p_d3d8_ds_key_t dk;
    (void)bs_mem_zero(c->host_mem, &dk, sizeof(dk));
    dk.z_enable       = (flags & P_D3D8_CLEAR_ZBUFFER) ? 1u : 0u;
    dk.z_write        = dk.z_enable;
    dk.z_func         = 8u; /* ALWAYS */
    dk.stencil_enable = (flags & P_D3D8_CLEAR_STENCIL) ? 1u : 0u;
    dk.stencil_fail   = 1u;
    dk.stencil_zfail  = 1u;
    dk.stencil_pass   = 3u; /* REPLACE */
    dk.stencil_func   = 8u; /* ALWAYS */
    dk.stencil_rmask  = 0xFFu;
    dk.stencil_wmask  = 0xFFu;
    bs_ds_id dsid     = p_d3d8_pipe_get_ds(dev->pipes, &dk);
    if (!BS_PSO_ID_IS_VALID(pid) || !BS_DS_ID_IS_VALID(dsid)) return P_D3D8_ERR_GPU;

    bs_core_cmd_set_pso_ids_t ps;
    (void)bs_mem_zero(c->host_mem, &ps, sizeof(ps));
    ps.pso_id = pid; ps.diag_slot = 1u;
    c->frame.enc_set_pso(c->enc, &ps);

    bs_core_cmd_set_ds_ids_t ds;
    (void)bs_mem_zero(c->host_mem, &ds, sizeof(ds));
    ds.ds_id = dsid; ds.stencil_ref = stencil & 0xFFu; ds.diag_slot = 1u;
    c->frame.enc_set_ds(c->enc, &ds);

    bs_core_raster_state_t rs;
    (void)bs_mem_zero(c->host_mem, &rs, sizeof(rs));
    rs.mask = BS_CORE_RASTER_FILL_MODE_BIT;
    c->frame.enc_set_raster_state(c->enc, &rs);

    bind_arg_buf(c, 0u, pc_buf, pc_off);

    uint32_t nrects = (rect_count > 0u) ? rect_count : 1u;
    for (uint32_t i = 0u; i < nrects; i++) {
        int32_t x0 = (rect_count > 0u && rects[i].left > vx0) ? rects[i].left : vx0;
        int32_t y0 = (rect_count > 0u && rects[i].top > vy0) ? rects[i].top : vy0;
        int32_t x1 = (rect_count > 0u && rects[i].right < vx1) ? rects[i].right : vx1;
        int32_t y1 = (rect_count > 0u && rects[i].bottom < vy1) ? rects[i].bottom : vy1;
        if (x0 >= x1 || y0 >= y1) continue;
        bs_core_viewport_scissor_t vs;
        (void)bs_mem_zero(c->host_mem, &vs, sizeof(vs));
        vs.vp_w = (float)rt_d.width; vs.vp_h = (float)rt_d.height; vs.vp_zfar = 1.0f;
        vs.sc_x = (uint32_t)x0; vs.sc_y = (uint32_t)y0;
        vs.sc_w = (uint32_t)(x1 - x0); vs.sc_h = (uint32_t)(y1 - y0);
        vs.cull_mode = BS_CORE_CULL_NONE; vs.winding = BS_CORE_WINDING_CW;
        c->frame.enc_set_viewport_scissor(c->enc, &vs);
        if (dc->anvil_stream && c->frame.stream_note_pso_draw) {
            c->frame.stream_note_pso_draw(dc->anvil_stream, pid, 1u);
        }
        bs_core_draw_t dr = { BS_CORE_PRIM_TRIANGLE, 0u, 3u, 1u, 0u, 0u };
        c->frame.enc_draw(c->enc, &dr);
    }
    return P_D3D8_OK;
}

int p_d3d8_svc_draw_prim(p_d3d8_dev_t *dev, uint32_t prim_type, uint32_t start_vtx, uint32_t prim_count) {
    if (!dev || !dev->draw || !dev->state) return P_D3D8_ERR_INVALID;
    if (prim_count == 0u) return P_D3D8_OK;
    p_d3d8_packed_draw_t pd;
    if (p_d3d8_state_pack_draw(dev, prim_type, 0u, &pd) != P_D3D8_OK) return P_D3D8_ERR_INVALID;

    if (npatch_active(dev, prim_type, pd.pretransformed)) {
        uint32_t vc  = prim_vertex_count(prim_type, prim_count);
        bs_mem_t *hm = dev->ctx->host_mem;
        uint32_t *seq = (uint32_t *)bs_mem_host_alloc(hm, (size_t)vc * sizeof(uint32_t), 16u);
        if (!seq) return P_D3D8_ERR_NOMEM;
        for (uint32_t i = 0u; i < vc; i++) seq[i] = start_vtx + i;
        p_d3d8_tess_mesh_t mesh;
        int rc = p_d3d8_tess_eval_npatch(dev, prim_type, seq, vc, nullptr, 0u, &mesh);
        bs_mem_host_free(hm, seq);
        return (rc == P_D3D8_OK) ? draw_tess_mesh(dev, &mesh) : rc;
    }
    return draw_execute(dev, &pd, prim_type, prim_count, start_vtx,
                        0, (bs_buf_id){ 0ull }, 0u, 0, 0, (bs_buf_id){ 0ull }, 0u);
}

int p_d3d8_svc_draw_indexed_prim(p_d3d8_dev_t *dev, uint32_t prim_type, uint32_t min_idx,
                                 uint32_t num_verts, uint32_t start_idx, uint32_t prim_count) {
    (void)min_idx; (void)num_verts;
    if (!dev || !dev->draw || !dev->state) return P_D3D8_ERR_INVALID;
    if (prim_count == 0u) return P_D3D8_OK;
    p_d3d8_packed_draw_t pd;
    if (p_d3d8_state_pack_draw(dev, prim_type, 0u, &pd) != P_D3D8_OK) return P_D3D8_ERR_INVALID;
    if (pd.ib_handle == 0u) return P_D3D8_ERR_INVALID;
    p_d3d8_buf_desc_t ib_d;
    uint8_t *ib_sh = nullptr;
    if (!p_d3d8_res_get_buf_info(dev->res, pd.ib_handle, &ib_d, &ib_sh)) return P_D3D8_ERR_INVALID;
    bs_buf_id ib_buf = p_d3d8_res_get_gpu_buf(dev->res, pd.ib_handle);
    if (!BS_BUF_ID_IS_VALID(ib_buf)) return P_D3D8_ERR_INVALID;
    int      is_u32  = (ib_d.format == P_D3D8_FMT_INDEX32) ? 1 : 0;
    uint32_t isz     = is_u32 ? 4u : 2u;

    if (npatch_active(dev, prim_type, pd.pretransformed) && ib_sh) {
        uint32_t vc  = prim_vertex_count(prim_type, prim_count);
        bs_mem_t *hm = dev->ctx->host_mem;
        uint32_t *seq = (uint32_t *)bs_mem_host_alloc(hm, (size_t)vc * sizeof(uint32_t), 16u);
        if (!seq) return P_D3D8_ERR_NOMEM;
        for (uint32_t i = 0u; i < vc; i++) {
            uint32_t idx = 0u;
            if (is_u32) (void)bs_mem_copy(nullptr, &idx, 4u, ib_sh + (size_t)(start_idx + i) * 4u, 4u);
            else {
                uint16_t u16 = 0u;
                (void)bs_mem_copy(nullptr, &u16, 2u, ib_sh + (size_t)(start_idx + i) * 2u, 2u);
                idx = u16;
            }
            seq[i] = idx + pd.base_vtx;
        }
        p_d3d8_tess_mesh_t mesh;
        int rc = p_d3d8_tess_eval_npatch(dev, prim_type, seq, vc, nullptr, 0u, &mesh);
        bs_mem_host_free(hm, seq);
        return (rc == P_D3D8_OK) ? draw_tess_mesh(dev, &mesh) : rc;
    }
    return draw_execute(dev, &pd, prim_type, prim_count, 0u,
                        1, ib_buf, start_idx * isz, is_u32, (int32_t)pd.base_vtx,
                        (bs_buf_id){ 0ull }, 0u);
}

int p_d3d8_svc_draw_prim_up(p_d3d8_dev_t *dev, uint32_t prim_type, uint32_t prim_count,
                            const void *vtx_data, uint32_t stride) {
    if (!dev || !dev->draw || !dev->state || !vtx_data || stride == 0u) return P_D3D8_ERR_INVALID;
    if (prim_count == 0u) return P_D3D8_OK;
    uint32_t vc = prim_vertex_count(prim_type, prim_count);
    if (vc == 0u) return P_D3D8_ERR_INVALID;

    p_d3d8_packed_draw_t pd;
    if (p_d3d8_state_pack_draw(dev, prim_type, stride, &pd) != P_D3D8_OK) return P_D3D8_ERR_INVALID;

    if (npatch_active(dev, prim_type, pd.pretransformed)) {
        bs_mem_t *hm  = dev->ctx->host_mem;
        uint32_t *seq = (uint32_t *)bs_mem_host_alloc(hm, (size_t)vc * sizeof(uint32_t), 16u);
        if (!seq) return P_D3D8_ERR_NOMEM;
        for (uint32_t i = 0u; i < vc; i++) seq[i] = i;
        p_d3d8_tess_mesh_t mesh;
        int rc = p_d3d8_tess_eval_npatch(dev, prim_type, seq, vc, vtx_data, stride, &mesh);
        bs_mem_host_free(hm, seq);
        return (rc == P_D3D8_OK) ? draw_tess_mesh(dev, &mesh) : rc;
    }

    bs_buf_id vb_buf = { 0ull };
    uint32_t  vb_off = 0u;
    if (!p_d3d8_bind_alloc_upload(dev->bind, vtx_data, vc * stride, &vb_buf, &vb_off)) {
        return P_D3D8_ERR_NOMEM;
    }

    if (prim_type == P_D3D8_PT_TRIANGLEFAN && pd.fill_mode != 1u) {
        bs_mem_t *hm  = dev->ctx->host_mem;
        uint32_t *fan = (uint32_t *)bs_mem_host_alloc(hm, (size_t)prim_count * 3u * sizeof(uint32_t), 16u);
        if (!fan) return P_D3D8_ERR_NOMEM;
        for (uint32_t i = 0u; i < prim_count; i++) {
            fan[i * 3u + 0u] = i + 1u;
            fan[i * 3u + 1u] = i + 2u;
            fan[i * 3u + 2u] = 0u;
        }
        bs_buf_id ib_buf = { 0ull };
        uint32_t  ib_off = 0u;
        int ok = p_d3d8_bind_alloc_upload(dev->bind, fan, prim_count * 3u * (uint32_t)sizeof(uint32_t),
                                          &ib_buf, &ib_off);
        bs_mem_host_free(hm, fan);
        if (!ok) return P_D3D8_ERR_NOMEM;
        return draw_execute(dev, &pd, P_D3D8_PT_TRIANGLELIST, prim_count, 0u,
                            1, ib_buf, ib_off, 1, 0, vb_buf, vb_off);
    }
    return draw_execute(dev, &pd, prim_type, prim_count, 0u,
                        0, (bs_buf_id){ 0ull }, 0u, 0, 0, vb_buf, vb_off);
}

int p_d3d8_svc_draw_indexed_prim_up(p_d3d8_dev_t *dev, uint32_t prim_type, uint32_t min_idx,
                                    uint32_t num_verts, uint32_t prim_count,
                                    const void *idx_data, uint32_t idx_fmt,
                                    const void *vtx_data, uint32_t stride) {
    if (!dev || !dev->draw || !dev->state || !idx_data || !vtx_data || stride == 0u) return P_D3D8_ERR_INVALID;
    if (prim_count == 0u) return P_D3D8_OK;
    uint32_t ic = prim_vertex_count(prim_type, prim_count);
    if (ic == 0u) return P_D3D8_ERR_INVALID;
    int      is_u32 = (idx_fmt == P_D3D8_FMT_INDEX32) ? 1 : 0;
    uint32_t isz    = is_u32 ? 4u : 2u;

    p_d3d8_packed_draw_t pd;
    if (p_d3d8_state_pack_draw(dev, prim_type, stride, &pd) != P_D3D8_OK) return P_D3D8_ERR_INVALID;

    if (npatch_active(dev, prim_type, pd.pretransformed)) {
        bs_mem_t *hm  = dev->ctx->host_mem;
        uint32_t *seq = (uint32_t *)bs_mem_host_alloc(hm, (size_t)ic * sizeof(uint32_t), 16u);
        if (!seq) return P_D3D8_ERR_NOMEM;
        for (uint32_t i = 0u; i < ic; i++) {
            if (is_u32) (void)bs_mem_copy(nullptr, &seq[i], 4u, (const uint8_t *)idx_data + (size_t)i * 4u, 4u);
            else {
                uint16_t u16 = 0u;
                (void)bs_mem_copy(nullptr, &u16, 2u, (const uint8_t *)idx_data + (size_t)i * 2u, 2u);
                seq[i] = u16;
            }
        }
        p_d3d8_tess_mesh_t mesh;
        int rc = p_d3d8_tess_eval_npatch(dev, prim_type, seq, ic, vtx_data, stride, &mesh);
        bs_mem_host_free(hm, seq);
        return (rc == P_D3D8_OK) ? draw_tess_mesh(dev, &mesh) : rc;
    }

    uint32_t total_verts = min_idx + num_verts;
    if (total_verts == 0u) return P_D3D8_ERR_INVALID;
    bs_buf_id vb_buf = { 0ull }, ib_buf = { 0ull };
    uint32_t  vb_off = 0u, ib_off = 0u;
    if (!p_d3d8_bind_alloc_upload(dev->bind, vtx_data, total_verts * stride, &vb_buf, &vb_off)) {
        return P_D3D8_ERR_NOMEM;
    }

    if (prim_type == P_D3D8_PT_TRIANGLEFAN && pd.fill_mode != 1u) {
        bs_mem_t *hm  = dev->ctx->host_mem;
        uint32_t *fan = (uint32_t *)bs_mem_host_alloc(hm, (size_t)prim_count * 3u * sizeof(uint32_t), 16u);
        if (!fan) return P_D3D8_ERR_NOMEM;
        uint32_t p0 = 0u;
        if (is_u32) (void)bs_mem_copy(nullptr, &p0, 4u, idx_data, 4u);
        else { uint16_t t0 = 0u; (void)bs_mem_copy(nullptr, &t0, 2u, idx_data, 2u); p0 = t0; }
        for (uint32_t i = 0u; i < prim_count; i++) {
            uint32_t a = 0u, b = 0u;
            if (is_u32) {
                (void)bs_mem_copy(nullptr, &a, 4u, (const uint8_t *)idx_data + (size_t)(i + 1u) * 4u, 4u);
                (void)bs_mem_copy(nullptr, &b, 4u, (const uint8_t *)idx_data + (size_t)(i + 2u) * 4u, 4u);
            } else {
                uint16_t ta = 0u, tb = 0u;
                (void)bs_mem_copy(nullptr, &ta, 2u, (const uint8_t *)idx_data + (size_t)(i + 1u) * 2u, 2u);
                (void)bs_mem_copy(nullptr, &tb, 2u, (const uint8_t *)idx_data + (size_t)(i + 2u) * 2u, 2u);
                a = ta; b = tb;
            }
            fan[i * 3u + 0u] = a;
            fan[i * 3u + 1u] = b;
            fan[i * 3u + 2u] = p0;
        }
        int ok = p_d3d8_bind_alloc_upload(dev->bind, fan, prim_count * 3u * (uint32_t)sizeof(uint32_t),
                                          &ib_buf, &ib_off);
        bs_mem_host_free(hm, fan);
        if (!ok) return P_D3D8_ERR_NOMEM;
        return draw_execute(dev, &pd, P_D3D8_PT_TRIANGLELIST, prim_count, 0u,
                            1, ib_buf, ib_off, 1, 0, vb_buf, vb_off);
    }
    if (!p_d3d8_bind_alloc_upload(dev->bind, idx_data, ic * isz, &ib_buf, &ib_off)) {
        return P_D3D8_ERR_NOMEM;
    }
    return draw_execute(dev, &pd, prim_type, prim_count, 0u,
                        1, ib_buf, ib_off, is_u32, 0, vb_buf, vb_off);
}

int p_d3d8_svc_draw_rect_patch(p_d3d8_dev_t *dev, uint32_t handle, const float num_segs[4],
                               const p_d3d8_rectpatch_info_t *info) {
    p_d3d8_tess_mesh_t mesh;
    int rc = p_d3d8_tess_eval_rect(dev, handle, num_segs, info, &mesh);
    return (rc == P_D3D8_OK) ? draw_tess_mesh(dev, &mesh) : rc;
}

int p_d3d8_svc_draw_tri_patch(p_d3d8_dev_t *dev, uint32_t handle, const float num_segs[3],
                              const p_d3d8_tripatch_info_t *info) {
    p_d3d8_tess_mesh_t mesh;
    int rc = p_d3d8_tess_eval_tri(dev, handle, num_segs, info, &mesh);
    return (rc == P_D3D8_OK) ? draw_tess_mesh(dev, &mesh) : rc;
}

int p_d3d8_svc_reset(p_d3d8_dev_t *dev, const p_d3d8_present_params_t *pp) {
    if (!dev || !dev->ctx || !dev->draw || !dev->state || !pp) return P_D3D8_ERR_INVALID;
    p_d3d8_ctx_t      *c  = dev->ctx;
    p_d3d8_draw_ctx_t *dc = dev->draw;

    p_d3d8_present_params_t norm = *pp;
    if (norm.backbuffer_width == 0u || norm.backbuffer_height == 0u) {
        uint32_t dw = 0u, dh = 0u;
        p_d3d8_host_display_metrics(c, &dw, &dh, nullptr);
        if (norm.backbuffer_width == 0u)  norm.backbuffer_width  = dw;
        if (norm.backbuffer_height == 0u) norm.backbuffer_height = dh;
    }
    if (norm.backbuffer_format == P_D3D8_FMT_UNKNOWN) norm.backbuffer_format = P_D3D8_FMT_X8R8G8B8;
    uint32_t samples = (norm.multisample_type <= 1u) ? 1u : norm.multisample_type;
    if (samples > 1u && norm.swap_effect != P_D3D8_SWAPEFFECT_DISCARD) return P_D3D8_ERR_INVALID;
    if (p_d3d8_svc_check_multisample(c, norm.backbuffer_format, samples) != P_D3D8_OK) return P_D3D8_ERR_INVALID;
    if (norm.enable_auto_ds) {
        if (p_d3d8_svc_check_depth_stencil(c, P_D3D8_FMT_X8R8G8B8, norm.backbuffer_format,
                                           norm.auto_ds_format) != P_D3D8_OK ||
            p_d3d8_svc_check_multisample(c, norm.auto_ds_format, samples) != P_D3D8_OK) {
            return P_D3D8_ERR_INVALID;
        }
    }

    (void)p_d3d8_submit_primary(dev, 1);
    dc->in_scene      = 0u;
    dc->resolve_dirty = 0u;
    if (dc->anvil_stream && c->frame.stream_reset) c->frame.stream_reset(dc->anvil_stream);
    if (dev->bind) p_d3d8_bind_begin_frame(dev->bind, dc->frame_index);

    p_d3d8_transient_tex_release(dev, &dc->resolve_tex, 1);
    p_d3d8_transient_tex_release(dev, &dc->present_tex, 1);
    p_d3d8_transient_tex_release(dev, &dc->pfx_out_tex, 1);
    if (dev->bb_tex_handle) { p_d3d8_svc_tex_destroy(dev, dev->bb_tex_handle); dev->bb_tex_handle = 0u; }
    if (dev->ds_tex_handle) { p_d3d8_svc_tex_destroy(dev, dev->ds_tex_handle); dev->ds_tex_handle = 0u; }

    p_d3d8_tex_desc_t bb_d;
    (void)bs_mem_zero(c->host_mem, &bb_d, sizeof(bb_d));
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
    if (dev->bb_tex_handle == 0u) return P_D3D8_ERR_NOMEM;

    if (norm.enable_auto_ds) {
        p_d3d8_tex_desc_t ds_d = bb_d;
        ds_d.format = norm.auto_ds_format;
        ds_d.usage  = P_D3D8_USAGE_DEPTHSTENCIL;
        dev->ds_tex_handle = p_d3d8_svc_tex_create(dev, &ds_d);
        if (dev->ds_tex_handle == 0u) return P_D3D8_ERR_NOMEM;
    }

    dev->pp = norm;
    p_d3d8_state_reset_defaults(dev->state, dev->bb_tex_handle, dev->ds_tex_handle,
                                norm.backbuffer_width, norm.backbuffer_height,
                                norm.enable_auto_ds ? 1 : 0);
    if (c->disp_svc && c->disp_svc->vt && c->disp_svc->vt->resize_layer) {
        c->disp_svc->vt->resize_layer(c->disp_svc->display, norm.backbuffer_width, norm.backbuffer_height);
    }
    return P_D3D8_OK;
}

int p_d3d8_svc_present(p_d3d8_dev_t *dev, const p_d3d8_rect_t *src_rect,
                       const p_d3d8_rect_t *dst_rect) {
    (void)dst_rect;
    if (!dev || !dev->ctx || !dev->draw || !dev->state) return P_D3D8_ERR_INVALID;
    p_d3d8_ctx_t      *c  = dev->ctx;
    p_d3d8_draw_ctx_t *dc = dev->draw;

    p_d3d8_draw_flush_pass(dev);

    p_d3d8_tex_desc_t bb_d;
    const p_d3d8_fmt_info_t *bb_f = nullptr;
    if (!dev->bb_tex_handle || !p_d3d8_res_get_tex_meta(dev->res, dev->bb_tex_handle, &bb_d, &bb_f, nullptr)) {
        return P_D3D8_ERR_INVALID;
    }
    bs_tex_id bb_tid = p_d3d8_res_get_gpu_tex(dev->res, dev->bb_tex_handle);
    if (!BS_TEX_ID_IS_VALID(bb_tid)) return P_D3D8_ERR_INVALID;

    if (bb_d.sample_count > 1u &&
        (dc->resolve_dirty || !BS_TEX_ID_IS_VALID(dc->resolve_tex.tex))) {
        bs_tex_id res_t = ensure_transient_tex(dev, &dc->resolve_tex, bb_d.width, bb_d.height,
                                               bb_f->mtl_fmt, 1u | 2u | (1u << 16));
        if (BS_TEX_ID_IS_VALID(res_t)) {
            p_d3d8_enc_ensure_open(dev);
            bs_core_pass_desc_t rpd;
            bs_anvil_pass_ids_t rids;
            (void)bs_mem_zero(c->host_mem, &rpd, sizeof(rpd));
            (void)bs_mem_zero(c->host_mem, &rids, sizeof(rids));
            rids.color_id          = bb_tid;
            rids.color_requested   = 1u;
            rids.resolve_id        = res_t;
            rids.resolve_requested = 1u;
            rpd.load_action        = BS_CORE_LOAD_LOAD;
            rpd.store_action       = BS_CORE_STORE_STORE;
            if (c->frame.emit_begin_pass(c->anvil, c->enc, &rpd, nullptr, &rids) == BS_ANVIL_OK) {
                (void)c->frame.emit_end_pass(c->anvil, c->enc);
                dc->resolve_dirty = 0u;
            }
        }
    }

    bs_tex_id pres_tid = (bb_d.sample_count > 1u && BS_TEX_ID_IS_VALID(dc->resolve_tex.tex))
                             ? dc->resolve_tex.tex : bb_tid;
    uint32_t  pres_fmt = bb_f->mtl_fmt;

    p_d3d8_gamma_ramp_t ramp;
    int has_gamma = p_d3d8_state_has_custom_gamma(dev->state, &ramp);
    int need_pass = (has_gamma || src_rect != nullptr || bb_f->mtl_fmt != BS_CORE_FMT_BGRA8_UNORM);
    if (need_pass) {
        bs_tex_id pt = ensure_transient_tex(dev, &dc->present_tex, bb_d.width, bb_d.height,
                                            BS_CORE_FMT_BGRA8_UNORM, 1u | 2u | (1u << 16));
        if (BS_TEX_ID_IS_VALID(pt)) {
            p_d3d8_pso_key_t pk;
            (void)bs_mem_zero(c->host_mem, &pk, sizeof(pk));
            pk.kind             = has_gamma ? P_D3D8_PIPE_PRESENT_GAMMA : P_D3D8_PIPE_PRESENT;
            pk.color_mtl_fmt    = BS_CORE_FMT_BGRA8_UNORM;
            pk.sample_count     = 1u;
            pk.color_write_mask = 0xFu;
            bs_pso_id pid       = p_d3d8_pipe_get_pso(dev->pipes, &pk);

            float uv[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
            if (src_rect && bb_d.width > 0u && bb_d.height > 0u) {
                uv[0] = (float)src_rect->left / (float)bb_d.width;
                uv[1] = (float)src_rect->top / (float)bb_d.height;
                uv[2] = (float)src_rect->right / (float)bb_d.width;
                uv[3] = (float)src_rect->bottom / (float)bb_d.height;
            }
            bs_buf_id uv_buf = { 0ull }, ramp_buf = { 0ull };
            uint32_t  uv_off = 0u, ramp_off = 0u;
            int ok = BS_PSO_ID_IS_VALID(pid) &&
                     p_d3d8_bind_alloc_upload(dev->bind, uv, sizeof(uv), &uv_buf, &uv_off);
            if (ok && has_gamma) {
                uint16_t lut[256 * 4];
                for (uint32_t i = 0u; i < 256u; i++) {
                    lut[i * 4u + 0u] = ramp.red[i];
                    lut[i * 4u + 1u] = ramp.green[i];
                    lut[i * 4u + 2u] = ramp.blue[i];
                    lut[i * 4u + 3u] = 65535u;
                }
                ok = p_d3d8_bind_alloc_upload(dev->bind, lut, sizeof(lut), &ramp_buf, &ramp_off);
            }
            if (ok) {
                p_d3d8_enc_ensure_open(dev);
                bs_core_pass_desc_t pd;
                bs_anvil_pass_ids_t ids;
                (void)bs_mem_zero(c->host_mem, &pd, sizeof(pd));
                (void)bs_mem_zero(c->host_mem, &ids, sizeof(ids));
                ids.color_id        = pt;
                ids.color_requested = 1u;
                pd.load_action      = BS_CORE_LOAD_DONT_CARE;
                pd.store_action     = BS_CORE_STORE_STORE;
                if (c->frame.emit_begin_pass(c->anvil, c->enc, &pd, nullptr, &ids) == BS_ANVIL_OK) {
                    bs_core_cmd_set_pso_ids_t ps;
                    (void)bs_mem_zero(c->host_mem, &ps, sizeof(ps));
                    ps.pso_id = pid; ps.diag_slot = 1u;
                    c->frame.enc_set_pso(c->enc, &ps);

                    bs_core_viewport_scissor_t vs;
                    (void)bs_mem_zero(c->host_mem, &vs, sizeof(vs));
                    vs.vp_w = (float)bb_d.width; vs.vp_h = (float)bb_d.height; vs.vp_zfar = 1.0f;
                    vs.sc_w = bb_d.width; vs.sc_h = bb_d.height;
                    vs.cull_mode = BS_CORE_CULL_NONE; vs.winding = BS_CORE_WINDING_CW;
                    c->frame.enc_set_viewport_scissor(c->enc, &vs);

                    bind_arg_buf(c, 0u, uv_buf, uv_off);
                    if (has_gamma) bind_arg_buf(c, P_D3D8_SLOT_FS_UTIL, ramp_buf, ramp_off);
                    bind_arg_tex(c, 0u, pres_tid);
                    bind_arg_smp(c, 0u, p_d3d8_res_get_dummy_smp(dev->res));
                    bs_core_draw_t dr = { BS_CORE_PRIM_TRIANGLE, 0u, 3u, 1u, 0u, 0u };
                    c->frame.enc_draw(c->enc, &dr);
                    (void)c->frame.emit_end_pass(c->anvil, c->enc);
                    pres_tid = pt;
                    pres_fmt = BS_CORE_FMT_BGRA8_UNORM;
                }
            }
        }
    }

    /* Optional Blacksmith Two-Lane Post-FX via "forge.polish.v1" + Anvil timeline [A1] */
    if (c->polish_svc && c->polish_svc->vt && c->polish_svc->vt->pfx_plan_frame &&
        c->frame.emit_polish_postfx) {
        bs_polish_pfx_exec_plan_t pplan;
        (void)bs_mem_zero(c->host_mem, &pplan, sizeof(pplan));
        if (c->polish_svc->vt->pfx_plan_frame(c->polish_svc->polish,
                                              BS_POLISH_PFX_PHASE_COMBINED,
                                              BS_POLISH_PFX_SPACE_SRGB_PERCEPTUAL,
                                              BS_POLISH_PFX_SPACE_SRGB_PERCEPTUAL,
                                              &pplan) == BS_CORE_OK &&
            !pplan.is_noop) {
            bs_tex_id pfx_dst = ensure_transient_tex(dev, &dc->pfx_out_tex, bb_d.width, bb_d.height,
                                                     BS_CORE_FMT_BGRA8_UNORM,
                                                     1u | 2u | 4u | (1u << 16));
            if (BS_TEX_ID_IS_VALID(pfx_dst)) {
                p_d3d8_enc_ensure_open(dev);
                bs_anvil_polish_pfx_ids_t pids;
                bs_polish_pfx_frame_desc_t fdesc;
                (void)bs_mem_zero(c->host_mem, &pids, sizeof(pids));
                (void)bs_mem_zero(c->host_mem, &fdesc, sizeof(fdesc));
                pids.src_color_id        = pres_tid;
                pids.dst_color_id        = pfx_dst;
                fdesc.width              = bb_d.width;
                fdesc.height             = bb_d.height;
                fdesc.src_mtl_fmt        = pres_fmt;
                fdesc.dst_mtl_fmt        = BS_CORE_FMT_BGRA8_UNORM;
                fdesc.input_color_space  = BS_POLISH_PFX_SPACE_SRGB_PERCEPTUAL;
                fdesc.output_color_space = BS_POLISH_PFX_SPACE_SRGB_PERCEPTUAL;
                fdesc.frame_index        = dc->frame_index;
                if (c->frame.emit_barrier) {
                    (void)c->frame.emit_barrier(c->anvil, c->enc);
                }
                if (c->frame.emit_stage_barrier) {
                    (void)c->frame.emit_stage_barrier(c->anvil, c->enc,
                                                      BS_CORE_STAGE_FRAGMENT_BIT,
                                                      BS_CORE_STAGE_DISPATCH_BIT);
                }
                if (c->frame.emit_polish_postfx(c->anvil, c->enc, BS_POLISH_PFX_PHASE_COMBINED,
                                                &pids, &fdesc) == BS_ANVIL_OK) {
                    if (c->frame.emit_stage_barrier) {
                        (void)c->frame.emit_stage_barrier(c->anvil, c->enc,
                                                          BS_CORE_STAGE_DISPATCH_BIT,
                                                          BS_CORE_STAGE_BLIT_BIT);
                    }
                    pres_tid = pfx_dst;
                }
            }
        }
    }

    uint64_t next_n = p_d3d8_retire_serial(c) + 1ull;
    p_d3d8_enc_ensure_open(dev);
    if (dev->enc_open) {
        if (c->disp_svc && c->disp_svc->vt && c->disp_svc->vt->present_copy) {
            c->disp_svc->vt->present_copy(c->disp_svc->display, c->enc, pres_tid, next_n);
        }
        c->frame.enc_end(c->enc);
        dev->enc_open = 0u;
        struct bs_core_cmd_enc *encs[1] = { c->enc };
        c->disp_svc->vt->commit_encoders(c->disp_svc->display, encs, 1u, next_n);
        dev->commit_seq = next_n;
        if (dev->bind) p_d3d8_bind_on_commit(dev->bind, next_n);
        if (c->frame.end_frame) c->frame.end_frame(c->anvil);
        if (dc->anvil_stream && c->frame.stream_reset) c->frame.stream_reset(dc->anvil_stream);
        int want_wait = !c->cfg.disable_vsync &&
                        (c->cfg.force_vsync ||
                         (!dev->pp.windowed &&
                          dev->pp.presentation_interval != P_D3D8_PRESENT_INTERVAL_IMMEDIATE));
        if (want_wait && c->sync_svc && c->sync_svc->vt) {
            (void)bs_forge_sync_wait_frame_done(c->sync_svc->sync, c->sync_svc->vt, next_n, 5000u);
        }
    }

    dc->frame_index++;
    if (dev->bind) p_d3d8_bind_begin_frame(dev->bind, dc->frame_index);
    bs_nibbler_add_counter(c->nibbler, P_D3D8_NIB_DOMAIN, "frames_presented", 1ull);
    return P_D3D8_OK;
}
