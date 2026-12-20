/*
 * d3d8.patron/src/p_d3d8_res.c
 * Pure-C23 Direct Forge/Anvil/Temper Buffer, 2D/Cube/3D/MSAA/DS Texture, and Sparse Palette Manager.
 *
 * ZERO legacy mtlhal::IDevice, ZERO custom GPU allocators, ZERO mutable globals, ZERO raw libc.
 * Every GPU buffer/texture/view/sampler goes directly through "forge.resource.v1",
 * every blit/readback goes through "forge.frame.v1" (Anvil + core_command),
 * every dimension/byte bound goes through "forge.temper.v1",
 * and every host allocation/lock goes through Bellows.
 */
#include "p_d3d8_internal.h"

#include <stddef.h>
#include <stdint.h>

#define D3D8_RES_INIT_CAP     64u
#define D3D8_PAL_PAGE_SHIFT   8u
#define D3D8_PAL_PAGE_SIZE    256u
#define D3D8_PAL_DIR_SIZE     256u /* 256 * 256 = 65,536 palettes */

typedef struct d3d8_buf_slot {
    uint8_t           alive;
    uint8_t           locked;
    uint8_t           lock_readonly;
    uint8_t           _pad;
    p_d3d8_buf_desc_t desc;
    bs_buf_id         gpu_buf;
    uint8_t          *shadow;
    uint32_t          lock_off;
    uint32_t          lock_len;
} d3d8_buf_slot_t;

typedef struct d3d8_tex_slot {
    uint8_t                  alive;
    uint8_t                  is_cube;
    uint8_t                  is_3d;
    uint8_t                  has_view;
    p_d3d8_tex_desc_t        desc;
    const p_d3d8_fmt_info_t *fmt;
    uint32_t                 anvil_slot;
    uint64_t                 content_ver;
    bs_tex_id                gpu_tex;
    bs_tex_id                view_tex;
} d3d8_tex_slot_t;

typedef struct d3d8_pal_slot {
    p_d3d8_pal_entry_t entries[P_D3D8_PALETTE_ENTRIES];
    uint64_t           version;
} d3d8_pal_slot_t;

typedef struct d3d8_pal_page {
    d3d8_pal_slot_t *slots[D3D8_PAL_PAGE_SIZE];
} d3d8_pal_page_t;

struct p_d3d8_res_mgr {
    p_d3d8_dev_t    *dev;
    bs_lock_t        lock;
    d3d8_buf_slot_t *bufs;
    uint32_t         buf_cap;
    d3d8_tex_slot_t *texs;
    uint32_t         tex_cap;
    d3d8_pal_page_t *pal_dir[D3D8_PAL_DIR_SIZE];
    uint32_t         cur_palette;
    uint64_t         next_pal_ver;
    bs_tex_id        dummy_2d;
    bs_tex_id        dummy_cube;
    bs_tex_id        dummy_3d;
    bs_smp_id        dummy_smp;
};

static uint32_t d3d8_mip_dim(uint32_t base, uint32_t mip) {
    uint32_t d = (mip < 32u) ? (base >> mip) : 0u;
    return d ? d : 1u;
}

static uint32_t d3d8_full_mip_count(uint32_t w, uint32_t h, uint32_t d) {
    uint32_t m = w;
    if (h > m) m = h;
    if (d > m) m = d;
    uint32_t levels = 1u;
    while (m > 1u) {
        m >>= 1;
        levels++;
    }
    return levels;
}

static uint32_t d3d8_align_up(uint32_t v, uint32_t align) {
    return (v + align - 1u) & ~(align - 1u);
}

static uint32_t d3d8_stg_bpr_align(const p_d3d8_ctx_t *c) {
    uint32_t cl = (c && c->temper_svc && c->temper_svc->profile)
                      ? c->temper_svc->profile->cache_line_bytes : 0u;
    if (cl >= 16u && cl <= 256u && (cl & (cl - 1u)) == 0u) return cl;
    return 16u;
}

static uint64_t d3d8_pending_retire_serial(const p_d3d8_dev_t *dev) {
    uint64_t s = p_d3d8_retire_serial(dev->ctx);
    return dev->enc_open ? (s + 1ull) : s;
}

static int d3d8_create_dummy_assets(p_d3d8_res_mgr_t *m) {
    p_d3d8_ctx_t *c = m->dev->ctx;
    const bs_forge_resource_contract_v1_t *rvt = c->res_svc->vt;
    struct bs_core_res *res = c->res_svc->res;

    bs_core_texture_desc_t td;
    (void)bs_mem_zero(c->host_mem, &td, sizeof(td));
    td.width        = 1u;
    td.height       = 1u;
    td.pixel_format = BS_CORE_FMT_BGRA8_UNORM;
    td.mip_levels   = 1u;
    td.sample_count = 1u;
    td.usage_flags  = 1u | (1u << 16); /* ShaderRead, 2D, 1 layer */
    m->dummy_2d     = rvt->create_tex(res, &td);

    td.usage_flags = 1u | (2u << 8) | (6u << 16); /* ShaderRead, Cube, 6 faces */
    m->dummy_cube  = rvt->create_tex(res, &td);

    td.usage_flags = 1u | (3u << 8) | (1u << 16); /* ShaderRead, 3D, depth 1 */
    m->dummy_3d    = rvt->create_tex(res, &td);

    /* Upload opaque white (0xFFFFFFFF) into dummy 2D via Forge upload_texture
     * (Core internal staging lane) and into Cube(6 faces)/3D via Anvil blit so
     * BS_CORE_STRICT sees RF_WRITTEN=1 and dummy_2d serves as the 1x1 white mask. */
    if (BS_TEX_ID_IS_VALID(m->dummy_2d) && BS_TEX_ID_IS_VALID(m->dummy_cube) &&
        BS_TEX_ID_IS_VALID(m->dummy_3d)) {
        uint32_t bpr = d3d8_stg_bpr_align(c);
        uint8_t  white_row[256];
        (void)bs_mem_fill(c->host_mem, white_row, 0xFFu, bpr);
        p_d3d8_enc_ensure_open(m->dev);

        int uploaded_2d = 0;
        if (c->frame.upload_texture) {
            bs_core_upload_tex_desc_t ud;
            (void)bs_mem_zero(c->host_mem, &ud, sizeof(ud));
            ud.width         = 1u;
            ud.height        = 1u;
            ud.bytes_per_row = bpr;
            ud.mip_level     = 0u;
            uploaded_2d = (c->frame.upload_texture(c->frame_svc->cmd, c->enc, m->dummy_2d,
                                                   &ud, white_row, bpr) == BS_CORE_OK);
        }

        bs_buf_id stg = rvt->create_buf(res, bpr, white_row, bpr);
        if (BS_BUF_ID_IS_VALID(stg)) {
            bs_anvil_blit_ids_t ids;
            bs_core_blit_copy_t cp;
            (void)bs_mem_zero(c->host_mem, &ids, sizeof(ids));
            (void)bs_mem_zero(c->host_mem, &cp, sizeof(cp));
            ids.src_buf      = stg;
            cp.copy_kind     = 2u; /* Buf -> Tex */
            cp.width         = 1u;
            cp.height        = 1u;
            cp.bytes_per_row = bpr;

            if (!uploaded_2d) {
                ids.dst_tex = m->dummy_2d;
                cp.reserved = 0u;
                (void)c->frame.emit_blit_copy(c->anvil, c->enc, &ids, &cp);
            }

            ids.dst_tex = m->dummy_cube;
            for (uint32_t f = 0u; f < 6u; f++) {
                cp.reserved = (f << 16);
                (void)c->frame.emit_blit_copy(c->anvil, c->enc, &ids, &cp);
            }

            ids.dst_tex = m->dummy_3d;
            cp.reserved = 0u;
            (void)c->frame.emit_blit_copy(c->anvil, c->enc, &ids, &cp);

            rvt->destroy_buf(res, stg, d3d8_pending_retire_serial(m->dev));
        }
    }

    bs_core_sampler_desc_t sd;
    (void)bs_mem_zero(c->host_mem, &sd, sizeof(sd));
    sd.addr_clamp = 1u;
    m->dummy_smp  = rvt->create_smp(res, &sd);

    return (BS_TEX_ID_IS_VALID(m->dummy_2d) && BS_TEX_ID_IS_VALID(m->dummy_cube) &&
            BS_TEX_ID_IS_VALID(m->dummy_3d) && BS_SMP_ID_IS_VALID(m->dummy_smp))
               ? 1 : 0;
}

static void d3d8_destroy_dummy_assets(p_d3d8_res_mgr_t *m, uint64_t serial) {
    p_d3d8_ctx_t *c = m->dev->ctx;
    const bs_forge_resource_contract_v1_t *rvt = c->res_svc->vt;
    struct bs_core_res *res = c->res_svc->res;
    if (BS_TEX_ID_IS_VALID(m->dummy_2d))   rvt->destroy_tex(res, m->dummy_2d, serial);
    if (BS_TEX_ID_IS_VALID(m->dummy_cube)) rvt->destroy_tex(res, m->dummy_cube, serial);
    if (BS_TEX_ID_IS_VALID(m->dummy_3d))   rvt->destroy_tex(res, m->dummy_3d, serial);
    if (BS_SMP_ID_IS_VALID(m->dummy_smp))  rvt->destroy_smp(res, m->dummy_smp, serial);
    m->dummy_2d.raw = m->dummy_cube.raw = m->dummy_3d.raw = m->dummy_smp.raw = 0ull;
}

p_d3d8_res_mgr_t *p_d3d8_res_mgr_create(p_d3d8_dev_t *dev) {
    if (!dev || !dev->ctx) return nullptr;
    bs_mem_t *hm = dev->ctx->host_mem;
    p_d3d8_res_mgr_t *m = (p_d3d8_res_mgr_t *)bs_mem_host_calloc(hm, 1u, sizeof(*m));
    if (!m) return nullptr;
    m->dev          = dev;
    m->lock         = (bs_lock_t)BS_LOCK_INIT;
    m->next_pal_ver = 2ull; /* version 1 reserved for default all-0xFF palette */

    m->bufs = (d3d8_buf_slot_t *)bs_mem_host_calloc(hm, D3D8_RES_INIT_CAP, sizeof(*m->bufs));
    m->texs = (d3d8_tex_slot_t *)bs_mem_host_calloc(hm, D3D8_RES_INIT_CAP, sizeof(*m->texs));
    if (!m->bufs || !m->texs || !d3d8_create_dummy_assets(m)) {
        p_d3d8_res_mgr_destroy(m);
        return nullptr;
    }
    m->buf_cap = D3D8_RES_INIT_CAP;
    m->tex_cap = D3D8_RES_INIT_CAP;
    return m;
}

static void d3d8_destroy_tex_slot(p_d3d8_ctx_t *c, d3d8_tex_slot_t *s, uint64_t serial) {
    if (!s->alive) return;
    uint32_t aslot = s->anvil_slot;
    if (aslot != 0u && c->anvil && c->frame.destroy_tex) {
        c->frame.destroy_tex(c->anvil, nullptr, aslot);
    }
    if (aslot != 0u) {
        p_d3d8_free_anvil_slot(c, aslot);
    }
    if (s->has_view && BS_TEX_ID_IS_VALID(s->view_tex) && s->view_tex.raw != s->gpu_tex.raw) {
        c->res_svc->vt->destroy_tex(c->res_svc->res, s->view_tex, serial);
    }
    if (BS_TEX_ID_IS_VALID(s->gpu_tex)) {
        c->res_svc->vt->destroy_tex(c->res_svc->res, s->gpu_tex, serial);
    }
    (void)bs_mem_zero(c->host_mem, s, sizeof(*s));
}

void p_d3d8_res_mgr_destroy(p_d3d8_res_mgr_t *m) {
    if (!m || !m->dev || !m->dev->ctx) return;
    p_d3d8_ctx_t *c = m->dev->ctx;
    bs_mem_t     *hm = c->host_mem;
    uint64_t      serial = d3d8_pending_retire_serial(m->dev);

    for (uint32_t i = 0u; i < m->buf_cap; i++) {
        if (!m->bufs[i].alive) continue;
        if (BS_BUF_ID_IS_VALID(m->bufs[i].gpu_buf)) {
            c->res_svc->vt->destroy_buf(c->res_svc->res, m->bufs[i].gpu_buf, serial);
        }
        bs_mem_host_free(hm, m->bufs[i].shadow);
        m->bufs[i].alive = 0u;
    }
    for (uint32_t i = 0u; i < m->tex_cap; i++) {
        d3d8_destroy_tex_slot(c, &m->texs[i], serial);
    }
    d3d8_destroy_dummy_assets(m, serial);

    for (uint32_t p = 0u; p < D3D8_PAL_DIR_SIZE; p++) {
        d3d8_pal_page_t *pg = m->pal_dir[p];
        if (!pg) continue;
        for (uint32_t s = 0u; s < D3D8_PAL_PAGE_SIZE; s++) {
            bs_mem_host_free(hm, pg->slots[s]);
        }
        bs_mem_host_free(hm, pg);
    }
    bs_mem_host_free(hm, m->bufs);
    bs_mem_host_free(hm, m->texs);
    bs_mem_host_free(hm, m);
}

bs_buf_id p_d3d8_res_get_gpu_buf(const p_d3d8_res_mgr_t *m, uint32_t h) {
    bs_buf_id inv = { 0ull };
    if (!m || h == 0u || h > m->buf_cap || !m->bufs[h - 1u].alive) return inv;
    return m->bufs[h - 1u].gpu_buf;
}

bs_tex_id p_d3d8_res_get_gpu_tex(const p_d3d8_res_mgr_t *m, uint32_t h) {
    bs_tex_id inv = { 0ull };
    if (!m || h == 0u || h > m->tex_cap || !m->texs[h - 1u].alive) return inv;
    return m->texs[h - 1u].gpu_tex;
}

bs_tex_id p_d3d8_res_get_view_tex(const p_d3d8_res_mgr_t *m, uint32_t h) {
    bs_tex_id inv = { 0ull };
    if (!m || h == 0u || h > m->tex_cap || !m->texs[h - 1u].alive) return inv;
    return m->texs[h - 1u].view_tex;
}

bs_tex_id p_d3d8_res_get_dummy_2d(const p_d3d8_res_mgr_t *m)   { bs_tex_id z = { 0ull }; return m ? m->dummy_2d   : z; }
bs_tex_id p_d3d8_res_get_dummy_cube(const p_d3d8_res_mgr_t *m) { bs_tex_id z = { 0ull }; return m ? m->dummy_cube : z; }
bs_tex_id p_d3d8_res_get_dummy_3d(const p_d3d8_res_mgr_t *m)   { bs_tex_id z = { 0ull }; return m ? m->dummy_3d   : z; }
bs_smp_id p_d3d8_res_get_dummy_smp(const p_d3d8_res_mgr_t *m)  { bs_smp_id z = { 0ull }; return m ? m->dummy_smp  : z; }

int p_d3d8_res_get_tex_meta(const p_d3d8_res_mgr_t *m, uint32_t h,
                            p_d3d8_tex_desc_t *out_desc,
                            const p_d3d8_fmt_info_t **out_fmt,
                            uint32_t *out_anvil_slot) {
    if (!m || h == 0u || h > m->tex_cap || !m->texs[h - 1u].alive) return 0;
    const d3d8_tex_slot_t *s = &m->texs[h - 1u];
    if (out_desc)       *out_desc       = s->desc;
    if (out_fmt)        *out_fmt        = s->fmt;
    if (out_anvil_slot) *out_anvil_slot = s->anvil_slot;
    return 1;
}

int p_d3d8_res_get_buf_info(const p_d3d8_res_mgr_t *m, uint32_t h,
                            p_d3d8_buf_desc_t *out_desc, uint8_t **out_shadow) {
    if (!m || h == 0u || h > m->buf_cap || !m->bufs[h - 1u].alive) return 0;
    const d3d8_buf_slot_t *s = &m->bufs[h - 1u];
    if (out_desc)   *out_desc   = s->desc;
    if (out_shadow) *out_shadow = s->shadow;
    return 1;
}

uint64_t p_d3d8_res_get_tex_ver(const p_d3d8_res_mgr_t *m, uint32_t handle) {
    if (!m || handle == 0u) return 0ull;
    p_d3d8_res_mgr_t *mm = (p_d3d8_res_mgr_t *)m;
    bs_lock_lock(&mm->lock);
    uint64_t v = (handle <= m->tex_cap && m->texs[handle - 1u].alive)
                     ? m->texs[handle - 1u].content_ver : 0ull;
    bs_lock_unlock(&mm->lock);
    return v;
}

int p_d3d8_res_get_cur_palette(const p_d3d8_res_mgr_t *m,
                               p_d3d8_pal_entry_t out[P_D3D8_PALETTE_ENTRIES],
                               uint64_t *out_ver) {
    if (!m || !out) return 0;
    uint32_t num = m->cur_palette;
    uint32_t pg  = num >> D3D8_PAL_PAGE_SHIFT;
    uint32_t si  = num & (D3D8_PAL_PAGE_SIZE - 1u);
    const d3d8_pal_slot_t *slot = (pg < D3D8_PAL_DIR_SIZE && m->pal_dir[pg]) ? m->pal_dir[pg]->slots[si] : nullptr;
    if (slot) {
        (void)bs_mem_copy(nullptr, out, sizeof(slot->entries), slot->entries, sizeof(slot->entries));
        if (out_ver) *out_ver = slot->version;
    } else {
        (void)bs_mem_fill(nullptr, out, 0xFFu, P_D3D8_PALETTE_ENTRIES * sizeof(p_d3d8_pal_entry_t));
        if (out_ver) *out_ver = 1ull;
    }
    return 1;
}

/* ============================================================================
 * Buffers (Temper clamp -> forge.resource.v1 create_buf/update_buf + DISCARD rename)
 * ============================================================================ */
static uint32_t d3d8_alloc_buf_slot_locked(p_d3d8_res_mgr_t *m) {
    for (uint32_t i = 0u; i < m->buf_cap; i++) {
        if (!m->bufs[i].alive) return i + 1u;
    }
    uint32_t new_cap = m->buf_cap * 2u;
    d3d8_buf_slot_t *nb = (d3d8_buf_slot_t *)bs_mem_host_calloc(
        m->dev->ctx->host_mem, new_cap, sizeof(*nb));
    if (!nb) return 0u;
    (void)bs_mem_copy(m->dev->ctx->host_mem, nb, (size_t)new_cap * sizeof(*nb),
                      m->bufs, (size_t)m->buf_cap * sizeof(*nb));
    bs_mem_host_free(m->dev->ctx->host_mem, m->bufs);
    uint32_t handle = m->buf_cap + 1u;
    m->bufs    = nb;
    m->buf_cap = new_cap;
    return handle;
}

uint32_t p_d3d8_svc_buf_create(p_d3d8_dev_t *dev, const p_d3d8_buf_desc_t *desc) {
    if (!dev || !dev->ctx || !dev->res || !desc || desc->byte_size == 0u) return 0u;
    p_d3d8_ctx_t *c = dev->ctx;
    uint64_t clamped = c->temper_svc->vt->clamp_buffer_bytes(
        c->temper_svc->temper, (uint64_t)desc->byte_size);
    if (clamped < (uint64_t)desc->byte_size) return 0u;

    uint8_t *shadow = (uint8_t *)bs_mem_host_calloc(c->host_mem, 1u, desc->byte_size);
    if (!shadow) return 0u;
    bs_buf_id bid = c->res_svc->vt->create_buf(c->res_svc->res, desc->byte_size, nullptr, 0u);
    if (!BS_BUF_ID_IS_VALID(bid)) {
        bs_mem_host_free(c->host_mem, shadow);
        return 0u;
    }

    p_d3d8_res_mgr_t *m = dev->res;
    bs_lock_lock(&m->lock);
    uint32_t handle = d3d8_alloc_buf_slot_locked(m);
    if (handle == 0u) {
        bs_lock_unlock(&m->lock);
        c->res_svc->vt->destroy_buf(c->res_svc->res, bid, p_d3d8_retire_serial(c));
        bs_mem_host_free(c->host_mem, shadow);
        return 0u;
    }
    d3d8_buf_slot_t *s = &m->bufs[handle - 1u];
    (void)bs_mem_zero(c->host_mem, s, sizeof(*s));
    s->alive   = 1u;
    s->desc    = *desc;
    s->gpu_buf = bid;
    s->shadow  = shadow;
    bs_lock_unlock(&m->lock);
    return handle;
}

int p_d3d8_svc_buf_lock(p_d3d8_dev_t *dev, uint32_t handle, uint32_t offset, uint32_t length,
                        uint32_t flags, void **out_ptr) {
    if (!dev || !dev->ctx || !dev->res || !out_ptr || handle == 0u) return P_D3D8_ERR_INVALID;
    p_d3d8_ctx_t     *c = dev->ctx;
    p_d3d8_res_mgr_t *m = dev->res;
    bs_lock_lock(&m->lock);
    if (handle > m->buf_cap || !m->bufs[handle - 1u].alive || m->bufs[handle - 1u].locked) {
        bs_lock_unlock(&m->lock);
        return P_D3D8_ERR_INVALID;
    }
    d3d8_buf_slot_t *s = &m->bufs[handle - 1u];
    uint32_t eff_len   = (length == 0u)
                             ? ((offset < s->desc.byte_size) ? (s->desc.byte_size - offset) : 0u)
                             : length;
    if (offset > s->desc.byte_size || eff_len > s->desc.byte_size - offset) {
        bs_lock_unlock(&m->lock);
        return P_D3D8_ERR_INVALID;
    }
    int is_ro      = (flags & P_D3D8_LOCK_READONLY) != 0u;
    int is_discard = (flags & P_D3D8_LOCK_DISCARD) != 0u;
    int is_noovw   = (flags & P_D3D8_LOCK_NOOVERWRITE) != 0u;
    if (is_discard && !is_ro) {
        bs_buf_id fresh = c->res_svc->vt->create_buf(c->res_svc->res, s->desc.byte_size, nullptr, 0u);
        if (!BS_BUF_ID_IS_VALID(fresh)) {
            bs_lock_unlock(&m->lock);
            return P_D3D8_ERR_NOMEM;
        }
        bs_buf_id old = s->gpu_buf;
        s->gpu_buf    = fresh;
        c->res_svc->vt->destroy_buf(c->res_svc->res, old, d3d8_pending_retire_serial(dev));
    } else if (!is_ro && !is_noovw && (dev->enc_open || dev->commit_seq > 0ull)) {
        uint64_t wait_seq = dev->commit_seq;
        int      need_sub = dev->enc_open ? 1 : 0;
        bs_lock_unlock(&m->lock);
        if (need_sub) {
            (void)p_d3d8_submit_primary(dev, 1);
        } else if (wait_seq > 0ull && c->sync_svc && c->sync_svc->vt) {
            (void)bs_forge_sync_wait_frame_done(c->sync_svc->sync, c->sync_svc->vt,
                                                wait_seq, 5000u);
        }
        bs_lock_lock(&m->lock);
        if (handle > m->buf_cap || !m->bufs[handle - 1u].alive || m->bufs[handle - 1u].locked) {
            bs_lock_unlock(&m->lock);
            return P_D3D8_ERR_INVALID;
        }
        s = &m->bufs[handle - 1u];
    }
    s->locked        = 1u;
    s->lock_readonly = (uint8_t)is_ro;
    s->lock_off      = offset;
    s->lock_len      = eff_len;
    *out_ptr         = s->shadow + offset;
    bs_lock_unlock(&m->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_buf_unlock(p_d3d8_dev_t *dev, uint32_t handle) {
    if (!dev || !dev->ctx || !dev->res || handle == 0u) return P_D3D8_ERR_INVALID;
    p_d3d8_ctx_t     *c = dev->ctx;
    p_d3d8_res_mgr_t *m = dev->res;
    bs_lock_lock(&m->lock);
    if (handle > m->buf_cap || !m->bufs[handle - 1u].alive || !m->bufs[handle - 1u].locked) {
        bs_lock_unlock(&m->lock);
        return P_D3D8_ERR_INVALID;
    }
    d3d8_buf_slot_t *s = &m->bufs[handle - 1u];
    int rc = P_D3D8_OK;
    if (!s->lock_readonly && s->lock_len > 0u) {
        if (c->res_svc->vt->update_buf(c->res_svc->res, s->gpu_buf, s->lock_off,
                                       s->shadow + s->lock_off, s->lock_len) != BS_CORE_OK) {
            rc = P_D3D8_ERR_GPU;
        }
    }
    s->locked = 0u;
    bs_lock_unlock(&m->lock);
    return rc;
}

int p_d3d8_svc_buf_readback(p_d3d8_dev_t *dev, uint32_t handle, uint32_t offset,
                            void *dst, uint32_t length) {
    if (!dev || !dev->ctx || !dev->res || !dst || handle == 0u || length == 0u) {
        return P_D3D8_ERR_INVALID;
    }
    if (dev->enc_open) (void)p_d3d8_submit_primary(dev, 1);
    p_d3d8_ctx_t     *c = dev->ctx;
    p_d3d8_res_mgr_t *m = dev->res;
    bs_lock_lock(&m->lock);
    if (handle > m->buf_cap || !m->bufs[handle - 1u].alive) {
        bs_lock_unlock(&m->lock);
        return P_D3D8_ERR_INVALID;
    }
    d3d8_buf_slot_t *s = &m->bufs[handle - 1u];
    if (offset > s->desc.byte_size || length > s->desc.byte_size - offset) {
        bs_lock_unlock(&m->lock);
        return P_D3D8_ERR_INVALID;
    }
    bs_buf_id bid = s->gpu_buf;
    bs_lock_unlock(&m->lock);
    int rc = c->frame.readback_buffer(c->frame_svc->cmd, bid, (uint64_t)offset, dst, length);
    return (rc == BS_CORE_OK) ? P_D3D8_OK : P_D3D8_ERR_GPU;
}

void p_d3d8_svc_buf_destroy(p_d3d8_dev_t *dev, uint32_t handle) {
    if (!dev || !dev->ctx || !dev->res || handle == 0u) return;
    p_d3d8_ctx_t     *c = dev->ctx;
    p_d3d8_res_mgr_t *m = dev->res;
    bs_lock_lock(&m->lock);
    if (handle <= m->buf_cap && m->bufs[handle - 1u].alive) {
        d3d8_buf_slot_t *s = &m->bufs[handle - 1u];
        if (BS_BUF_ID_IS_VALID(s->gpu_buf)) {
            c->res_svc->vt->destroy_buf(c->res_svc->res, s->gpu_buf, d3d8_pending_retire_serial(dev));
        }
        bs_mem_host_free(c->host_mem, s->shadow);
        (void)bs_mem_zero(c->host_mem, s, sizeof(*s));
    }
    bs_lock_unlock(&m->lock);
}

/* ============================================================================
 * Textures (2D / Cube / 3D / MSAA / DS, Swizzle Views, Anvil P3b & Blit Transfers)
 * ============================================================================ */
static uint32_t d3d8_alloc_tex_slot_locked(p_d3d8_res_mgr_t *m) {
    for (uint32_t i = 0u; i < m->tex_cap; i++) {
        if (!m->texs[i].alive) return i + 1u;
    }
    uint32_t new_cap = m->tex_cap * 2u;
    d3d8_tex_slot_t *nt = (d3d8_tex_slot_t *)bs_mem_host_calloc(
        m->dev->ctx->host_mem, new_cap, sizeof(*nt));
    if (!nt) return 0u;
    (void)bs_mem_copy(m->dev->ctx->host_mem, nt, (size_t)new_cap * sizeof(*nt),
                      m->texs, (size_t)m->tex_cap * sizeof(*nt));
    bs_mem_host_free(m->dev->ctx->host_mem, m->texs);
    uint32_t handle = m->tex_cap + 1u;
    m->texs    = nt;
    m->tex_cap = new_cap;
    return handle;
}

static int d3d8_validate_tex_create(p_d3d8_ctx_t *c, const p_d3d8_tex_desc_t *in,
                                    const p_d3d8_fmt_info_t **out_fmt,
                                    p_d3d8_tex_desc_t *out_norm) {
    const p_d3d8_fmt_info_t *f = p_d3d8_fmt_lookup(in->format);
    if (!f || in->width == 0u || in->height == 0u) return 0;
    if ((f->flags & P_D3D8_FMT_FLAG_BC) != 0u &&
        !c->temper_svc->vt->has_feature(c->temper_svc->temper, BS_TEMPER_FEAT_BC_COMPRESSION)) {
        return 0;
    }
    p_d3d8_tex_desc_t n = *in;
    n.sample_count      = (n.sample_count <= 1u) ? 1u : n.sample_count;
    if (p_d3d8_svc_check_multisample(c, n.format, n.sample_count) != P_D3D8_OK) return 0;

    uint32_t dim_kind = BS_TEMPER_TEX_DIM_2D;
    if (n.rtype == P_D3D8_RTYPE_CUBETEXTURE) {
        if (n.width != n.height || n.sample_count > 1u) return 0;
        dim_kind = BS_TEMPER_TEX_DIM_CUBE;
        n.depth  = 1u;
    } else if (n.rtype == P_D3D8_RTYPE_VOLUMETEXTURE) {
        if (p_d3d8_fmt_block_dim(f) > 1u || (f->flags & P_D3D8_FMT_FLAG_DS) != 0u ||
            (n.usage & P_D3D8_USAGE_RENDERTARGET) != 0u || n.sample_count > 1u) {
            return 0;
        }
        dim_kind = BS_TEMPER_TEX_DIM_3D;
        n.depth  = n.depth ? n.depth : 1u;
    } else {
        n.depth = 1u;
    }
    uint32_t dim_layers = (dim_kind == BS_TEMPER_TEX_DIM_CUBE) ? 6u : n.depth;
    if (!c->temper_svc->vt->validate_tex_dims(c->temper_svc->temper, dim_kind,
                                              n.width, n.height, dim_layers)) {
        return 0;
    }
    uint32_t max_mips = d3d8_full_mip_count(n.width, n.height, n.depth);
    if (n.sample_count > 1u) {
        n.mip_levels = 1u;
    } else if (n.mip_levels == 0u || n.mip_levels > max_mips) {
        n.mip_levels = max_mips;
    }
    *out_fmt  = f;
    *out_norm = n;
    return 1;
}

uint32_t p_d3d8_svc_tex_create(p_d3d8_dev_t *dev, const p_d3d8_tex_desc_t *desc) {
    if (!dev || !dev->ctx || !dev->res || !desc) return 0u;
    p_d3d8_ctx_t            *c = dev->ctx;
    const p_d3d8_fmt_info_t *f = nullptr;
    p_d3d8_tex_desc_t        n;
    if (!d3d8_validate_tex_create(c, desc, &f, &n)) return 0u;

    int is_ds   = (f->flags & P_D3D8_FMT_FLAG_DS) != 0u;
    int is_rt   = (n.usage & P_D3D8_USAGE_RENDERTARGET) != 0u;
    int is_cube = (n.rtype == P_D3D8_RTYPE_CUBETEXTURE) ? 1 : 0;
    int is_3d   = (n.rtype == P_D3D8_RTYPE_VOLUMETEXTURE) ? 1 : 0;
    int need_sw = (!is_ds && n.sample_count <= 1u && f->swizzle_pack != P_D3D8_SWZ_IDENT) ? 1 : 0;

    uint32_t uflags = is_ds ? 2u : (n.sample_count > 1u ? 2u : (1u | (is_rt ? 2u : 0u)));
    if (need_sw) uflags |= 16u; /* MTLTextureUsagePixelFormatView */
    if (is_cube)      uflags |= (2u << 8) | (6u << 16);
    else if (is_3d)   uflags |= (3u << 8) | ((n.depth & 0xFFFFu) << 16);
    else              uflags |= (1u << 16);

    bs_core_texture_desc_t td;
    (void)bs_mem_zero(c->host_mem, &td, sizeof(td));
    td.width        = n.width;
    td.height       = n.height;
    td.pixel_format = f->mtl_fmt;
    td.mip_levels   = n.mip_levels;
    td.sample_count = n.sample_count;
    td.usage_flags  = uflags;

    bs_tex_id gpu_tex = c->res_svc->vt->create_tex(c->res_svc->res, &td);
    if (!BS_TEX_ID_IS_VALID(gpu_tex)) return 0u;

    bs_tex_id view_tex = gpu_tex;
    if (need_sw) {
        bs_core_tex_view_desc_t vd;
        (void)bs_mem_zero(c->host_mem, &vd, sizeof(vd));
        vd.pixel_format = f->mtl_fmt;
        vd.swizzle      = f->swizzle_pack;
        view_tex = c->res_svc->vt->create_tex_view(c->res_svc->res, gpu_tex, &vd);
        if (!BS_TEX_ID_IS_VALID(view_tex)) {
            c->res_svc->vt->destroy_tex(c->res_svc->res, gpu_tex, p_d3d8_retire_serial(c));
            return 0u;
        }
    }

    p_d3d8_res_mgr_t *m = dev->res;
    bs_lock_lock(&m->lock);
    uint32_t handle = d3d8_alloc_tex_slot_locked(m);
    if (handle == 0u) {
        bs_lock_unlock(&m->lock);
        if (need_sw) c->res_svc->vt->destroy_tex(c->res_svc->res, view_tex, p_d3d8_retire_serial(c));
        c->res_svc->vt->destroy_tex(c->res_svc->res, gpu_tex, p_d3d8_retire_serial(c));
        return 0u;
    }
    uint32_t anvil_slot = p_d3d8_alloc_anvil_slot(c);

    d3d8_tex_slot_t *s = &m->texs[handle - 1u];
    (void)bs_mem_zero(c->host_mem, s, sizeof(*s));
    s->alive      = 1u;
    s->is_cube    = (uint8_t)is_cube;
    s->is_3d      = (uint8_t)is_3d;
    s->has_view   = (uint8_t)need_sw;
    s->desc       = n;
    s->fmt        = f;
    s->anvil_slot = anvil_slot;
    s->gpu_tex    = gpu_tex;
    s->view_tex   = view_tex;
    bs_lock_unlock(&m->lock);

    if (anvil_slot != 0u && c->anvil && c->frame.register_tex) {
        c->frame.register_tex(c->anvil, anvil_slot, 1u, gpu_tex,
                              n.width, n.height, f->mtl_fmt, n.mip_levels,
                              n.sample_count,
                              (uint8_t)(BS_ANVIL_TEX_VALID | BS_ANVIL_TEX_PINNED));
    }
    return handle;
}

typedef struct d3d8_box_plan {
    uint32_t x, y, w, h;
    uint32_t z_start, z_count;
} d3d8_box_plan_t;

static int d3d8_resolve_box(const d3d8_tex_slot_t *s, uint32_t mip, uint32_t slice,
                            const p_d3d8_box_t *box, int allow_msaa, d3d8_box_plan_t *out) {
    if (mip >= s->desc.mip_levels || (!allow_msaa && s->desc.sample_count > 1u)) return 0;
    uint32_t mw = d3d8_mip_dim(s->desc.width, mip);
    uint32_t mh = d3d8_mip_dim(s->desc.height, mip);
    uint32_t md = s->is_3d ? d3d8_mip_dim(s->desc.depth, mip) : (s->is_cube ? 6u : 1u);

    uint32_t x0 = box ? box->left   : 0u;
    uint32_t y0 = box ? box->top    : 0u;
    uint32_t x1 = box ? box->right  : mw;
    uint32_t y1 = box ? box->bottom : mh;
    if (x0 >= x1 || y0 >= y1 || x1 > mw || y1 > mh) return 0;

    uint32_t z0 = 0u, z1 = 1u;
    if (s->is_3d) {
        z0 = box ? box->front : slice;
        z1 = box ? box->back  : (z0 + 1u);
        if (z0 >= z1 || z1 > md) return 0;
    } else {
        if (slice >= md) return 0;
        z0 = slice;
        z1 = slice + 1u;
    }
    out->x       = x0;
    out->y       = y0;
    out->w       = x1 - x0;
    out->h       = y1 - y0;
    out->z_start = z0;
    out->z_count = z1 - z0;
    return 1;
}

int p_d3d8_svc_tex_upload(p_d3d8_dev_t *dev, uint32_t handle, uint32_t mip, uint32_t slice,
                          const p_d3d8_box_t *box_or_null, const void *src,
                          uint32_t row_pitch, uint32_t slice_pitch) {
    if (!dev || !dev->ctx || !dev->res || !src || handle == 0u) return P_D3D8_ERR_INVALID;
    p_d3d8_ctx_t     *c = dev->ctx;
    p_d3d8_res_mgr_t *m = dev->res;

    bs_lock_lock(&m->lock);
    if (handle > m->tex_cap || !m->texs[handle - 1u].alive) {
        bs_lock_unlock(&m->lock);
        return P_D3D8_ERR_INVALID;
    }
    d3d8_tex_slot_t snap = m->texs[handle - 1u];
    bs_lock_unlock(&m->lock);

    if ((snap.fmt->flags & P_D3D8_FMT_FLAG_STENCIL) != 0u) return P_D3D8_ERR_UNSUPP;
    d3d8_box_plan_t bp;
    if (!d3d8_resolve_box(&snap, mip, slice, box_or_null, 0, &bp)) return P_D3D8_ERR_INVALID;

    uint32_t d3d_rb   = p_d3d8_fmt_row_bytes(c, snap.fmt, bp.w, 0);
    uint32_t mtl_rb   = p_d3d8_fmt_row_bytes(c, snap.fmt, bp.w, 1);
    uint32_t rows     = p_d3d8_fmt_row_count(snap.fmt, bp.h);
    uint32_t src_rp   = row_pitch ? row_pitch : d3d_rb;
    uint32_t src_sp   = slice_pitch ? slice_pitch : (src_rp * rows);
    uint32_t stg_bpr  = d3d8_align_up(mtl_rb, d3d8_stg_bpr_align(c));
    uint64_t sl_bytes = (uint64_t)stg_bpr * (uint64_t)rows;
    uint64_t tot      = sl_bytes * (uint64_t)bp.z_count;
    if (src_rp < d3d_rb || tot == 0ull || tot > (uint64_t)UINT32_MAX) return P_D3D8_ERR_INVALID;

    uint8_t *tmp = (uint8_t *)bs_mem_host_alloc(c->host_mem, tot, 16u);
    if (!tmp) return P_D3D8_ERR_NOMEM;
    for (uint32_t z = 0u; z < bp.z_count; z++) {
        p_d3d8_fmt_convert_to_mtl(snap.fmt,
                                  (const uint8_t *)src + (size_t)z * src_sp, src_rp,
                                  tmp + (size_t)z * (size_t)sl_bytes, stg_bpr, bp.w, rows);
    }

    p_d3d8_draw_flush_pass(dev);
    p_d3d8_enc_ensure_open(dev);

    /* Fast path: full-mip 2D upload through Forge's internal Core staging lanes (zero Patron create_buf). */
    uint32_t mip_w = d3d8_mip_dim(snap.desc.width, mip);
    uint32_t mip_h = d3d8_mip_dim(snap.desc.height, mip);
    int uploaded = 0;
    if (!snap.is_cube && !snap.is_3d && bp.x == 0u && bp.y == 0u &&
        bp.w == mip_w && bp.h == mip_h && bp.z_start == 0u && bp.z_count == 1u &&
        c->frame.upload_texture) {
        bs_core_upload_tex_desc_t ud;
        (void)bs_mem_zero(c->host_mem, &ud, sizeof(ud));
        ud.slot          = snap.anvil_slot;
        ud.gen           = 1u;
        ud.width         = bp.w;
        ud.height        = bp.h;
        ud.bytes_per_row = stg_bpr;
        ud.mip_level     = mip;
        if (c->frame.upload_texture(c->frame_svc->cmd, c->enc, snap.gpu_tex,
                                    &ud, tmp, (uint32_t)tot) == BS_CORE_OK) {
            uploaded = 1;
        }
    }

    if (!uploaded) {
        bs_buf_id stg = c->res_svc->vt->create_buf(c->res_svc->res, tot, tmp, (uint32_t)tot);
        if (!BS_BUF_ID_IS_VALID(stg)) {
            bs_mem_host_free(c->host_mem, tmp);
            return P_D3D8_ERR_NOMEM;
        }
        bs_anvil_blit_ids_t ids;
        (void)bs_mem_zero(c->host_mem, &ids, sizeof(ids));
        ids.src_buf = stg;
        ids.dst_tex = snap.gpu_tex;

        for (uint32_t z = 0u; z < bp.z_count; z++) {
            bs_core_blit_copy_t cp;
            (void)bs_mem_zero(c->host_mem, &cp, sizeof(cp));
            cp.copy_kind     = 2u; /* Buf -> Tex */
            cp.src_offset    = (uint32_t)(z * sl_bytes);
            cp.dst_offset    = (bp.x & 0xFFFFu) | ((bp.y & 0xFFFFu) << 16);
            cp.width         = bp.w;
            cp.height        = bp.h;
            cp.bytes_per_row = stg_bpr;
            cp.reserved      = (mip & 0xFFFFu) | (((bp.z_start + z) & 0xFFFFu) << 16);
            (void)c->frame.emit_blit_copy(c->anvil, c->enc, &ids, &cp);
        }
        c->res_svc->vt->destroy_buf(c->res_svc->res, stg, d3d8_pending_retire_serial(dev));
    }
    bs_mem_host_free(c->host_mem, tmp);
    bs_lock_lock(&m->lock);
    if (handle <= m->tex_cap && m->texs[handle - 1u].alive) m->texs[handle - 1u].content_ver++;
    bs_lock_unlock(&m->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_tex_copy(p_d3d8_dev_t *dev,
                        uint32_t src_h, uint32_t src_mip, uint32_t src_slice,
                        const p_d3d8_box_t *src_box_or_null,
                        uint32_t dst_h, uint32_t dst_mip, uint32_t dst_slice,
                        uint32_t dst_x, uint32_t dst_y, uint32_t dst_z) {
    if (!dev || !dev->ctx || !dev->res || src_h == 0u || dst_h == 0u) return P_D3D8_ERR_INVALID;
    p_d3d8_ctx_t     *c = dev->ctx;
    p_d3d8_res_mgr_t *m = dev->res;

    bs_lock_lock(&m->lock);
    if (src_h > m->tex_cap || dst_h > m->tex_cap ||
        !m->texs[src_h - 1u].alive || !m->texs[dst_h - 1u].alive) {
        bs_lock_unlock(&m->lock);
        return P_D3D8_ERR_INVALID;
    }
    d3d8_tex_slot_t ss = m->texs[src_h - 1u];
    d3d8_tex_slot_t ds = m->texs[dst_h - 1u];
    bs_lock_unlock(&m->lock);

    if (ss.fmt->mtl_fmt != ds.fmt->mtl_fmt || ss.desc.sample_count != ds.desc.sample_count) {
        return P_D3D8_ERR_UNSUPP;
    }
    d3d8_box_plan_t sbp;
    if (!d3d8_resolve_box(&ss, src_mip, src_slice, src_box_or_null, 0, &sbp)) return P_D3D8_ERR_INVALID;
    if (dst_mip >= ds.desc.mip_levels) return P_D3D8_ERR_INVALID;

    uint32_t dmw = d3d8_mip_dim(ds.desc.width, dst_mip);
    uint32_t dmh = d3d8_mip_dim(ds.desc.height, dst_mip);
    uint32_t dmd = ds.is_3d ? d3d8_mip_dim(ds.desc.depth, dst_mip) : (ds.is_cube ? 6u : 1u);
    uint32_t dz0 = ds.is_3d ? dst_z : dst_slice;
    if (dst_x + sbp.w > dmw || dst_y + sbp.h > dmh || dz0 + sbp.z_count > dmd) {
        return P_D3D8_ERR_INVALID;
    }

    p_d3d8_draw_flush_pass(dev);
    p_d3d8_enc_ensure_open(dev);
    uint32_t src_xy = (sbp.x & 0xFFFFu) | ((sbp.y & 0xFFFFu) << 16);
    uint32_t dst_xy = (dst_x & 0xFFFFu) | ((dst_y & 0xFFFFu) << 16);

    if (c->anvil && c->frame.copy_tex && ss.anvil_slot != 0u && ds.anvil_slot != 0u) {
        for (uint32_t z = 0u; z < sbp.z_count; z++) {
            uint32_t pack = BS_CORE_T2T_PACK(src_mip, sbp.z_start + z, dst_mip, dz0 + z);
            (void)c->frame.copy_tex(c->anvil, c->enc, ss.anvil_slot, 1u, src_xy,
                                    ds.anvil_slot, 1u, dst_xy, sbp.w, sbp.h, pack, 1);
        }
    } else {
        bs_anvil_blit_ids_t ids;
        (void)bs_mem_zero(c->host_mem, &ids, sizeof(ids));
        ids.src_tex = ss.gpu_tex;
        ids.dst_tex = ds.gpu_tex;

        for (uint32_t z = 0u; z < sbp.z_count; z++) {
            bs_core_blit_copy_t cp;
            (void)bs_mem_zero(c->host_mem, &cp, sizeof(cp));
            cp.copy_kind  = 3u; /* Tex -> Tex */
            cp.src_offset = src_xy;
            cp.dst_offset = dst_xy;
            cp.width      = sbp.w;
            cp.height     = sbp.h;
            cp.reserved   = BS_CORE_T2T_PACK(src_mip, sbp.z_start + z, dst_mip, dz0 + z);
            (void)c->frame.emit_blit_copy(c->anvil, c->enc, &ids, &cp);
        }
    }
    bs_lock_lock(&m->lock);
    if (dst_h <= m->tex_cap && m->texs[dst_h - 1u].alive) m->texs[dst_h - 1u].content_ver++;
    bs_lock_unlock(&m->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_tex_readback(p_d3d8_dev_t *dev, uint32_t handle, uint32_t mip, uint32_t slice,
                            const p_d3d8_box_t *box_or_null, void *dst,
                            uint32_t row_pitch, uint32_t slice_pitch) {
    if (!dev || !dev->ctx || !dev->res || !dst || handle == 0u) return P_D3D8_ERR_INVALID;
    p_d3d8_ctx_t     *c = dev->ctx;
    p_d3d8_res_mgr_t *m = dev->res;

    bs_lock_lock(&m->lock);
    if (handle > m->tex_cap || !m->texs[handle - 1u].alive) {
        bs_lock_unlock(&m->lock);
        return P_D3D8_ERR_INVALID;
    }
    d3d8_tex_slot_t snap = m->texs[handle - 1u];
    bs_lock_unlock(&m->lock);

    if ((snap.fmt->flags & P_D3D8_FMT_FLAG_STENCIL) != 0u) {
        bs_nibbler_fault(c->nibbler, P_D3D8_NIB_DOMAIN, BS_NIB_LEVEL_WARN,
                         "tex_readback_stencil_unsupp", __func__, handle, snap.desc.format,
                         BS_NIB_FMT_U32, "mip", mip);
        return P_D3D8_ERR_UNSUPP;
    }
    int is_msaa_color = (snap.desc.sample_count > 1u &&
                         (snap.fmt->flags & P_D3D8_FMT_FLAG_DS) == 0u) ? 1 : 0;
    d3d8_box_plan_t bp;
    if (!d3d8_resolve_box(&snap, mip, slice, box_or_null, is_msaa_color, &bp)) {
        bs_nibbler_fault(c->nibbler, P_D3D8_NIB_DOMAIN, BS_NIB_LEVEL_WARN,
                         "tex_readback_bad_box", __func__, handle, snap.desc.sample_count,
                         BS_NIB_FMT_U16_PAIR, "wh",
                         ((snap.desc.width & 0xFFFFu) << 16) | (snap.desc.height & 0xFFFFu));
        return P_D3D8_ERR_INVALID;
    }

    uint32_t d3d_rb   = p_d3d8_fmt_row_bytes(c, snap.fmt, bp.w, 0);
    uint32_t mtl_rb   = p_d3d8_fmt_row_bytes(c, snap.fmt, bp.w, 1);
    uint32_t rows     = p_d3d8_fmt_row_count(snap.fmt, bp.h);
    uint32_t dst_rp   = row_pitch ? row_pitch : d3d_rb;
    uint32_t dst_sp   = slice_pitch ? slice_pitch : (dst_rp * rows);
    uint32_t stg_bpr  = d3d8_align_up(mtl_rb, d3d8_stg_bpr_align(c));
    uint64_t sl_bytes = (uint64_t)stg_bpr * (uint64_t)rows;
    uint64_t tot      = sl_bytes * (uint64_t)bp.z_count;
    if (dst_rp < d3d_rb || tot == 0ull || tot > (uint64_t)UINT32_MAX) {
        bs_nibbler_fault(c->nibbler, P_D3D8_NIB_DOMAIN, BS_NIB_LEVEL_WARN,
                         "tex_readback_bad_pitch", __func__, dst_rp, d3d_rb,
                         BS_NIB_FMT_U32, "rows", rows);
        return P_D3D8_ERR_INVALID;
    }

    uint8_t *tmp = (uint8_t *)bs_mem_host_alloc(c->host_mem, tot, 16u);
    if (!tmp) return P_D3D8_ERR_NOMEM;

    p_d3d8_draw_flush_pass(dev);

    bs_tex_id              src_tid = snap.gpu_tex;
    p_d3d8_transient_tex_t ms_res;
    (void)bs_mem_zero(c->host_mem, &ms_res, sizeof(ms_res));
    if (is_msaa_color) {
        p_d3d8_enc_ensure_open(dev);
        bs_core_texture_desc_t rtd;
        (void)bs_mem_zero(c->host_mem, &rtd, sizeof(rtd));
        rtd.width        = snap.desc.width;
        rtd.height       = snap.desc.height;
        rtd.pixel_format = snap.fmt->mtl_fmt;
        rtd.mip_levels   = 1u;
        rtd.sample_count = 1u;
        rtd.usage_flags  = 1u | 2u | (1u << 16);
        if (!p_d3d8_transient_tex_alloc(c, &rtd, &ms_res)) {
            bs_mem_host_free(c->host_mem, tmp);
            return P_D3D8_ERR_NOMEM;
        }
        bs_core_pass_desc_t pd;
        bs_anvil_pass_ids_t pids;
        (void)bs_mem_zero(c->host_mem, &pd, sizeof(pd));
        (void)bs_mem_zero(c->host_mem, &pids, sizeof(pids));
        pids.color_id          = snap.gpu_tex;
        pids.color_requested   = 1u;
        pids.resolve_id        = ms_res.tex;
        pids.resolve_requested = 1u;
        pd.load_action         = BS_CORE_LOAD_LOAD;
        pd.store_action        = BS_CORE_STORE_STORE;
        if (c->frame.emit_begin_pass(c->anvil, c->enc, &pd, nullptr, &pids) == BS_ANVIL_OK) {
            (void)c->frame.emit_end_pass(c->anvil, c->enc);
            src_tid = ms_res.tex;
        }
    }

    int rc = BS_CORE_ERR_INVALID;
    /* Fast path: 2D mip-0 (0,0) readbacks (incl. 1x1 BB LockRect) via Forge readback_texture. */
    if (!snap.is_cube && !snap.is_3d && mip == 0u && bp.x == 0u && bp.y == 0u &&
        bp.z_start == 0u && bp.z_count == 1u && c->frame.readback_texture) {
        (void)p_d3d8_submit_primary(dev, 1);
        rc = c->frame.readback_texture(c->frame_svc->cmd, src_tid, 0u,
                                       snap.anvil_slot, 1u, bp.w, bp.h,
                                       stg_bpr, tmp, (uint32_t)tot);
    } else {
        bs_buf_id stg = c->res_svc->vt->create_buf(c->res_svc->res, tot, nullptr, 0u);
        if (!BS_BUF_ID_IS_VALID(stg)) {
            p_d3d8_transient_tex_release(dev, &ms_res, 0);
            bs_mem_host_free(c->host_mem, tmp);
            return P_D3D8_ERR_NOMEM;
        }
        p_d3d8_enc_ensure_open(dev);
        bs_anvil_blit_ids_t ids;
        (void)bs_mem_zero(c->host_mem, &ids, sizeof(ids));
        ids.src_tex = src_tid;
        ids.dst_buf = stg;

        for (uint32_t z = 0u; z < bp.z_count; z++) {
            bs_core_blit_copy_t cp;
            (void)bs_mem_zero(c->host_mem, &cp, sizeof(cp));
            cp.copy_kind     = 1u; /* Tex -> Buf */
            cp.src_offset    = (bp.x & 0xFFFFu) | ((bp.y & 0xFFFFu) << 16);
            cp.dst_offset    = (uint32_t)(z * sl_bytes);
            cp.width         = bp.w;
            cp.height        = bp.h;
            cp.bytes_per_row = stg_bpr;
            cp.reserved      = (mip & 0xFFFFu) | (((bp.z_start + z) & 0xFFFFu) << 16);
            (void)c->frame.emit_blit_copy(c->anvil, c->enc, &ids, &cp);
        }

        (void)p_d3d8_submit_primary(dev, 1);
        rc = c->frame.readback_buffer(c->frame_svc->cmd, stg, 0ull, tmp, (uint32_t)tot);
        c->res_svc->vt->destroy_buf(c->res_svc->res, stg, p_d3d8_retire_serial(c));
    }
    p_d3d8_transient_tex_release(dev, &ms_res, 1);
    if (rc != BS_CORE_OK) {
        bs_nibbler_fault(c->nibbler, P_D3D8_NIB_DOMAIN, BS_NIB_LEVEL_ERROR,
                         "tex_readback_gpu_err", __func__, handle, (uint32_t)tot,
                         BS_NIB_FMT_I32, "rc", (uint32_t)rc);
        bs_mem_host_free(c->host_mem, tmp);
        return P_D3D8_ERR_GPU;
    }

    for (uint32_t z = 0u; z < bp.z_count; z++) {
        p_d3d8_fmt_convert_from_mtl(snap.fmt,
                                    tmp + (size_t)z * (size_t)sl_bytes, stg_bpr,
                                    (uint8_t *)dst + (size_t)z * dst_sp, dst_rp, bp.w, rows);
    }
    bs_mem_host_free(c->host_mem, tmp);
    return P_D3D8_OK;
}

void p_d3d8_svc_tex_destroy(p_d3d8_dev_t *dev, uint32_t handle) {
    if (!dev || !dev->ctx || !dev->res || handle == 0u) return;
    p_d3d8_draw_on_tex_destroyed(dev, handle);
    p_d3d8_res_mgr_t *m = dev->res;
    bs_lock_lock(&m->lock);
    if (handle <= m->tex_cap && m->texs[handle - 1u].alive) {
        d3d8_destroy_tex_slot(dev->ctx, &m->texs[handle - 1u], d3d8_pending_retire_serial(dev));
    }
    bs_lock_unlock(&m->lock);
}

/* ============================================================================
 * 65,536-Slot Sparse PaletteSet (P8 / A8P8)
 * ============================================================================ */
int p_d3d8_svc_palette_set(p_d3d8_dev_t *dev, uint32_t num,
                           const p_d3d8_pal_entry_t entries[P_D3D8_PALETTE_ENTRIES]) {
    if (!dev || !dev->ctx || !dev->res || !entries || num >= P_D3D8_MAX_PALETTES) {
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_res_mgr_t *m  = dev->res;
    bs_mem_t         *hm = dev->ctx->host_mem;
    uint32_t          pg = num >> D3D8_PAL_PAGE_SHIFT;
    uint32_t          si = num & (D3D8_PAL_PAGE_SIZE - 1u);

    bs_lock_lock(&m->lock);
    if (!m->pal_dir[pg]) {
        m->pal_dir[pg] = (d3d8_pal_page_t *)bs_mem_host_calloc(hm, 1u, sizeof(d3d8_pal_page_t));
        if (!m->pal_dir[pg]) {
            bs_lock_unlock(&m->lock);
            return P_D3D8_ERR_NOMEM;
        }
    }
    d3d8_pal_slot_t *slot = m->pal_dir[pg]->slots[si];
    if (!slot) {
        slot = (d3d8_pal_slot_t *)bs_mem_host_calloc(hm, 1u, sizeof(*slot));
        if (!slot) {
            bs_lock_unlock(&m->lock);
            return P_D3D8_ERR_NOMEM;
        }
        (void)bs_mem_fill(hm, slot->entries, 0xFFu, sizeof(slot->entries));
        slot->version          = 1ull;
        m->pal_dir[pg]->slots[si] = slot;
    }
    if (bs_mem_cmp(slot->entries, entries, sizeof(slot->entries)) != 0) {
        (void)bs_mem_copy(hm, slot->entries, sizeof(slot->entries), entries, sizeof(slot->entries));
        slot->version = m->next_pal_ver++;
    }
    bs_lock_unlock(&m->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_palette_get(const p_d3d8_dev_t *dev, uint32_t num,
                           p_d3d8_pal_entry_t out[P_D3D8_PALETTE_ENTRIES]) {
    if (!dev || !dev->ctx || !dev->res || !out || num >= P_D3D8_MAX_PALETTES) {
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_res_mgr_t *m  = dev->res;
    bs_mem_t         *hm = dev->ctx->host_mem;
    uint32_t          pg = num >> D3D8_PAL_PAGE_SHIFT;
    uint32_t          si = num & (D3D8_PAL_PAGE_SIZE - 1u);

    bs_lock_lock(&m->lock);
    const d3d8_pal_slot_t *slot = m->pal_dir[pg] ? m->pal_dir[pg]->slots[si] : nullptr;
    if (slot) {
        (void)bs_mem_copy(hm, out, sizeof(slot->entries), slot->entries, sizeof(slot->entries));
    } else {
        (void)bs_mem_fill(hm, out, 0xFFu, P_D3D8_PALETTE_ENTRIES * sizeof(p_d3d8_pal_entry_t));
    }
    bs_lock_unlock(&m->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_palette_set_current(p_d3d8_dev_t *dev, uint32_t num) {
    if (!dev || !dev->res || num >= P_D3D8_MAX_PALETTES) return P_D3D8_ERR_INVALID;
    bs_lock_lock(&dev->res->lock);
    dev->res->cur_palette = num;
    bs_lock_unlock(&dev->res->lock);
    return P_D3D8_OK;
}

uint32_t p_d3d8_svc_palette_get_current(const p_d3d8_dev_t *dev) {
    if (!dev || !dev->res) return 0u;
    bs_lock_lock(&dev->res->lock);
    uint32_t cur = dev->res->cur_palette;
    bs_lock_unlock(&dev->res->lock);
    return cur;
}
