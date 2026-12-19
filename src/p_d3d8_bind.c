/*
 * d3d8.patron/src/p_d3d8_bind.c
 * Opaque Pure-C23 Direct3D 8 Tongs Tier-2 Binding Engine.
 *
 * Uses Forge's direct binding contract (Tongs) exclusively for Tier-2 Argument Buffer
 * layout planning, guard/zero-filled tables, 3-frame pre-sliced UMA rings, pass caching,
 * single-batch writes, and ArgumentTable binding. ZERO raw libc, ZERO mutable globals.
 */
#include "p_d3d8_bind.h"

#include "bs_bellows_hash.h"
#include "bs_forge_runtime_contract.h"

#include <stddef.h>
#include <stdint.h>

#define D3D8_BIND_RING_FRAMES    3u
#define D3D8_BIND_ZERO_ENTRIES   32u   /* 256 bytes zero-filled fallback table */
#define D3D8_BIND_UCACHE_MAX     4096u /* Max uniform block eligible for same-epoch dedup */
#define D3D8_BIND_UCACHE_SLOTS   2u    /* [0]: large (>512 B, vs_u); [1]: small (<=512 B, fs_u) */
#define D3D8_BIND_UCACHE_SPLIT   512u

static const bs_tongs_binding_decl_t kD3d8DrawDecls[P_D3D8_BIND_DECL_COUNT] = {
    [P_D3D8_BIND_DECL_STREAMS]   = { BS_TONGS_DECL_RESOURCE,         8u, 0u },
    [P_D3D8_BIND_DECL_VS_U]      = { BS_TONGS_DECL_DYNAMIC_BUFFER,   1u, 0u },
    [P_D3D8_BIND_DECL_FS_U]      = { BS_TONGS_DECL_DYNAMIC_BUFFER,   1u, 0u },
    [P_D3D8_BIND_DECL_VS_C]      = { BS_TONGS_DECL_DYNAMIC_BUFFER,   1u, 0u },
    [P_D3D8_BIND_DECL_PS_C]      = { BS_TONGS_DECL_DYNAMIC_BUFFER,   1u, 0u },
    [P_D3D8_BIND_DECL_PALETTE]   = { BS_TONGS_DECL_RESOURCE,         1u, 0u },
    [P_D3D8_BIND_DECL_LINE]      = { BS_TONGS_DECL_RESOURCE,         2u, 0u },
    [P_D3D8_BIND_DECL_TEX2D_SMP] = { BS_TONGS_DECL_COMBINED_SAMPLER, 8u, 0u },
    [P_D3D8_BIND_DECL_TEXCUBE]   = { BS_TONGS_DECL_RESOURCE,         8u, 0u },
    [P_D3D8_BIND_DECL_TEX3D]     = { BS_TONGS_DECL_RESOURCE,         8u, 0u },
    [P_D3D8_BIND_DECL_TEXCOVER]  = { BS_TONGS_DECL_RESOURCE,         8u, 0u },
};

typedef struct d3d8_bind_ucache {
    uint64_t hash;
    uint32_t bytes;
    uint32_t heap_off;
    uint32_t ring_idx;
    uint32_t ring_epoch;
    uint8_t  valid;
    uint8_t  _pad[3];
    uint8_t  copy[D3D8_BIND_UCACHE_MAX];
} d3d8_bind_ucache_t;

struct p_d3d8_bind {
    p_d3d8_bind_deps_t     deps;
    bs_tongs_stream_t     *stream;
    bs_buf_id              zero_buf;
    bs_tongs_layout_plan_t plan;
    bs_tongs_slot_out_t    slots[P_D3D8_BIND_DECL_COUNT];
    uint64_t               ring_commit_seq[D3D8_BIND_RING_FRAMES];
    uint32_t               align_bytes;
    uint32_t               tex_epoch;
    d3d8_bind_ucache_t     ucache[D3D8_BIND_UCACHE_SLOTS];
};

static uint32_t bind_pow2_align(uint32_t raw) {
    uint32_t a = 16u;
    if (raw < 16u) raw = 64u;
    if (raw > 256u) raw = 256u;
    while (a < raw && a < 256u) a <<= 1u;
    return a;
}

static uint32_t bind_align_up(uint32_t v, uint32_t a) {
    return (v + (a - 1u)) & ~(a - 1u);
}

static void bind_ucache_reset(p_d3d8_bind_t *b) {
    for (uint32_t i = 0u; i < D3D8_BIND_UCACHE_SLOTS; i++) {
        b->ucache[i].valid = 0u;
    }
}

static int bind_alloc_slice(p_d3d8_bind_t *b, uint32_t aligned_bytes, uint32_t *out_off) {
    const bs_forge_binding_contract_v1_t *vt = b->deps.tongs_vt;
    if (!vt->stream_can_alloc(b->stream, aligned_bytes)) {
        if (b->deps.flush_wait_cb) {
            (void)b->deps.flush_wait_cb(b->deps.cb_ctx);
        }
        uint32_t r = vt->stream_ring_idx(b->stream) % D3D8_BIND_RING_FRAMES;
        b->ring_commit_seq[r] = 0ull;
        (void)vt->stream_begin(b->stream, r, 0u, 1u);
        bind_ucache_reset(b);
        if (!vt->stream_can_alloc(b->stream, aligned_bytes)) return 0;
    }
    return vt->stream_alloc(b->stream, aligned_bytes, out_off, nullptr, nullptr) == BS_TONGS_OK;
}

static int bind_push_buf(const p_d3d8_bind_t *b, uint32_t arg_id, bs_buf_id bid, uint32_t byte_off) {
    bs_tongs_entry_t e;
    (void)bs_mem_zero(b->deps.host_mem, &e, sizeof(e));
    e.kind        = BS_TONGS_KIND_BUFFER;
    e.byte_offset = arg_id * 8u;
    if (BS_BUF_ID_IS_VALID(bid)) {
        e.handle_raw = bid.raw;
        e.extra_u64  = (uint64_t)byte_off;
    } else {
        e.handle_raw = b->zero_buf.raw;
        e.extra_u64  = 0ull;
    }
    return b->deps.tongs_vt->stream_writer_push(b->stream, &e) == BS_TONGS_OK;
}

static int bind_push_tex(const p_d3d8_bind_t *b, uint32_t arg_id, bs_tex_id tid) {
    bs_tongs_entry_t e;
    (void)bs_mem_zero(b->deps.host_mem, &e, sizeof(e));
    e.kind        = BS_TONGS_KIND_TEXTURE;
    e.byte_offset = arg_id * 8u;
    e.handle_raw  = tid.raw;
    return b->deps.tongs_vt->stream_writer_push(b->stream, &e) == BS_TONGS_OK;
}

static int bind_push_smp(const p_d3d8_bind_t *b, uint32_t arg_id, bs_smp_id sid) {
    bs_tongs_entry_t e;
    (void)bs_mem_zero(b->deps.host_mem, &e, sizeof(e));
    e.kind        = BS_TONGS_KIND_SAMPLER;
    e.byte_offset = arg_id * 8u;
    e.handle_raw  = sid.raw;
    return b->deps.tongs_vt->stream_writer_push(b->stream, &e) == BS_TONGS_OK;
}

p_d3d8_bind_t *p_d3d8_bind_create(const p_d3d8_bind_deps_t *deps) {
    if (!deps || !deps->tongs || !deps->tongs_vt || !deps->res_svc || !deps->res_svc->vt ||
        !deps->tongs_vt->plan_layout || !deps->tongs_vt->table_create ||
        !deps->tongs_vt->stream_create || !deps->tongs_vt->stream_begin ||
        !deps->tongs_vt->stream_alloc || !deps->tongs_vt->stream_can_alloc ||
        !deps->tongs_vt->stream_writer_begin || !deps->tongs_vt->stream_writer_push ||
        !deps->tongs_vt->stream_writer_flush || !deps->tongs_vt->table_bind ||
        !deps->tongs_vt->heap_buf) {
        return nullptr;
    }

    bs_mem_t *hm = deps->host_mem;
    p_d3d8_bind_t *b = (p_d3d8_bind_t *)bs_mem_host_calloc(hm, 1u, sizeof(*b));
    if (!b) return nullptr;

    b->deps        = *deps;
    b->align_bytes = bind_pow2_align(deps->align_bytes);
    b->tex_epoch   = 1u;

    if (deps->tongs_vt->plan_layout(kD3d8DrawDecls, P_D3D8_BIND_DECL_COUNT,
                                    b->slots, &b->plan) != BS_TONGS_OK ||
        !b->plan.fits_argbuf || b->plan.total_bytes == 0u ||
        b->plan.total_slots > BS_TONGS_MAX_BATCH) {
        bs_mem_host_free(hm, b);
        return nullptr;
    }

    if (deps->tongs_vt->table_create(deps->tongs, D3D8_BIND_ZERO_ENTRIES,
                                     BS_TONGS_TABLE_FLAG_ZERO_FILL, &b->zero_buf) != BS_TONGS_OK ||
        !BS_BUF_ID_IS_VALID(b->zero_buf)) {
        bs_mem_host_free(hm, b);
        return nullptr;
    }

    uint8_t zeros[D3D8_BIND_ZERO_ENTRIES * 8u];
    (void)bs_mem_zero(hm, zeros, sizeof(zeros));
    (void)deps->res_svc->vt->update_buf(deps->res_svc->res, b->zero_buf, 0u, zeros, (uint32_t)sizeof(zeros));

    b->stream = deps->tongs_vt->stream_create(deps->tongs);
    if (!b->stream) {
        if (deps->tongs_vt->table_destroy) {
            deps->tongs_vt->table_destroy(deps->tongs, b->zero_buf, 0ull);
        }
        bs_mem_host_free(hm, b);
        return nullptr;
    }
    (void)deps->tongs_vt->stream_begin(b->stream, 0u, 0u, 1u);
    return b;
}

void p_d3d8_bind_destroy(p_d3d8_bind_t *b, uint64_t retire_serial) {
    if (!b) return;
    const bs_forge_binding_contract_v1_t *vt = b->deps.tongs_vt;
    if (b->stream && vt && vt->stream_destroy) {
        vt->stream_destroy(b->stream);
        b->stream = nullptr;
    }
    if (BS_BUF_ID_IS_VALID(b->zero_buf) && b->deps.tongs && vt && vt->table_destroy) {
        vt->table_destroy(b->deps.tongs, b->zero_buf, retire_serial);
        b->zero_buf.raw = 0ull;
    }
    bs_mem_host_free(b->deps.host_mem, b);
}

bs_buf_id p_d3d8_bind_heap_buf(const p_d3d8_bind_t *b) {
    if (!b || !b->deps.tongs || !b->deps.tongs_vt || !b->deps.tongs_vt->heap_buf) {
        return (bs_buf_id){ 0ull };
    }
    return b->deps.tongs_vt->heap_buf(b->deps.tongs);
}

bs_buf_id p_d3d8_bind_zero_buf(const p_d3d8_bind_t *b) {
    return b ? b->zero_buf : (bs_buf_id){ 0ull };
}

void p_d3d8_bind_begin_frame(p_d3d8_bind_t *b, uint32_t frame_index) {
    if (!b || !b->stream) return;
    uint32_t next_r = frame_index % D3D8_BIND_RING_FRAMES;
    uint64_t wait_n = b->ring_commit_seq[next_r];
    if (wait_n > 0ull && b->deps.sync_svc && b->deps.sync_svc->vt) {
        (void)bs_forge_sync_wait_frame_done(b->deps.sync_svc->sync, b->deps.sync_svc->vt,
                                            wait_n, 5000u);
    }
    b->ring_commit_seq[next_r] = 0ull;
    (void)b->deps.tongs_vt->stream_begin(b->stream, frame_index, 0u, 1u);
    bind_ucache_reset(b);
}

void p_d3d8_bind_on_commit(p_d3d8_bind_t *b, uint64_t commit_seq) {
    if (!b || !b->stream || commit_seq == 0ull) return;
    uint32_t r = b->deps.tongs_vt->stream_ring_idx(b->stream) % D3D8_BIND_RING_FRAMES;
    if (commit_seq > b->ring_commit_seq[r]) {
        b->ring_commit_seq[r] = commit_seq;
    }
}

void p_d3d8_bind_begin_pass(p_d3d8_bind_t *b) {
    if (!b || !b->stream || !b->deps.tongs_vt->stream_pass_cache_begin) return;
    b->deps.tongs_vt->stream_pass_cache_begin(b->stream);
}

void p_d3d8_bind_end_pass(p_d3d8_bind_t *b) {
    if (!b || !b->stream || !b->deps.tongs_vt->stream_pass_cache_end) return;
    b->deps.tongs_vt->stream_pass_cache_end(b->stream);
}

void p_d3d8_bind_on_tex_changed(p_d3d8_bind_t *b) {
    if (!b) return;
    b->tex_epoch++;
    if (b->tex_epoch == 0u) b->tex_epoch = 1u;
    if (b->stream && b->deps.tongs_vt->stream_pass_cache_invalidate) {
        b->deps.tongs_vt->stream_pass_cache_invalidate(b->stream);
    }
}

void p_d3d8_bind_ensure_space(p_d3d8_bind_t *b, uint32_t bytes) {
    if (!b || !b->stream || bytes == 0u) return;
    uint32_t need = bind_align_up(bytes, b->align_bytes);
    const bs_forge_binding_contract_v1_t *vt = b->deps.tongs_vt;
    if (!vt->stream_can_alloc(b->stream, need)) {
        if (b->deps.flush_wait_cb) {
            (void)b->deps.flush_wait_cb(b->deps.cb_ctx);
        }
        uint32_t r = vt->stream_ring_idx(b->stream) % D3D8_BIND_RING_FRAMES;
        b->ring_commit_seq[r] = 0ull;
        (void)vt->stream_begin(b->stream, r, 0u, 1u);
        bind_ucache_reset(b);
    }
}

int p_d3d8_bind_alloc_upload(p_d3d8_bind_t *b, const void *data, uint32_t bytes,
                             bs_buf_id *out_buf, uint32_t *out_off) {
    if (!b || !b->stream || !data || bytes == 0u || !out_off) return 0;
    bs_buf_id hbuf = p_d3d8_bind_heap_buf(b);
    if (!BS_BUF_ID_IS_VALID(hbuf)) return 0;

    const bs_forge_binding_contract_v1_t *vt = b->deps.tongs_vt;
    uint32_t cur_r  = vt->stream_ring_idx(b->stream);
    uint32_t cur_ep = vt->stream_ring_epoch(b->stream, cur_r);
    int      cacheable = (bytes <= D3D8_BIND_UCACHE_MAX) ? 1 : 0;
    uint32_t cslot     = (bytes > D3D8_BIND_UCACHE_SPLIT) ? 0u : 1u;
    uint64_t h         = 0ull;

    if (cacheable) {
        h = bs_hash_fnv64_bytes(BS_HASH_FNV64_SEED, data, (size_t)bytes);
        const d3d8_bind_ucache_t *uc = &b->ucache[cslot];
        if (uc->valid && uc->ring_idx == cur_r && uc->ring_epoch == cur_ep &&
            uc->bytes == bytes && uc->hash == h && bs_mem_cmp(uc->copy, data, (uint64_t)bytes) == 0) {
            if (out_buf) *out_buf = hbuf;
            *out_off = uc->heap_off;
            return 1;
        }
    }

    uint32_t need = bind_align_up(bytes, b->align_bytes);
    uint32_t off  = 0u;
    if (!bind_alloc_slice(b, need, &off)) return 0;
    if (b->deps.res_svc->vt->update_buf(b->deps.res_svc->res, hbuf, off, data, bytes) != BS_CORE_OK) {
        return 0;
    }
    if (cacheable) {
        d3d8_bind_ucache_t *uc = &b->ucache[cslot];
        uc->hash       = h;
        uc->bytes      = bytes;
        uc->heap_off   = off;
        uc->ring_idx   = vt->stream_ring_idx(b->stream);
        uc->ring_epoch = vt->stream_ring_epoch(b->stream, uc->ring_idx);
        uc->valid      = 1u;
        (void)bs_mem_copy(b->deps.host_mem, uc->copy, sizeof(uc->copy), data, (uint64_t)bytes);
    }
    if (out_buf) *out_buf = hbuf;
    *out_off = off;
    return 1;
}

static int bind_write_draw_entries(const p_d3d8_bind_t *b, const p_d3d8_draw_bind_desc_t *d) {
    for (uint32_t i = 0u; i < 8u; i++) {
        if (!bind_push_buf(b, (uint32_t)b->slots[P_D3D8_BIND_DECL_STREAMS].arg_id + i,
                           d->stream_bufs[i], d->stream_offs[i])) {
            return 0;
        }
    }
    if (!bind_push_buf(b, b->slots[P_D3D8_BIND_DECL_VS_U].arg_id, d->vs_u_buf, d->vs_u_off) ||
        !bind_push_buf(b, b->slots[P_D3D8_BIND_DECL_FS_U].arg_id, d->fs_u_buf, d->fs_u_off) ||
        !bind_push_buf(b, b->slots[P_D3D8_BIND_DECL_VS_C].arg_id, d->vs_c_buf, d->vs_c_off) ||
        !bind_push_buf(b, b->slots[P_D3D8_BIND_DECL_PS_C].arg_id, d->ps_c_buf, d->ps_c_off) ||
        !bind_push_buf(b, b->slots[P_D3D8_BIND_DECL_PALETTE].arg_id, d->pal_buf, d->pal_off) ||
        !bind_push_buf(b, (uint32_t)b->slots[P_D3D8_BIND_DECL_LINE].arg_id + 0u,
                       d->line_draw_buf, d->line_draw_off) ||
        !bind_push_buf(b, (uint32_t)b->slots[P_D3D8_BIND_DECL_LINE].arg_id + 1u,
                       d->line_idx_buf, d->line_idx_off)) {
        return 0;
    }
    for (uint32_t i = 0u; i < 8u; i++) {
        if (!bind_push_tex(b, (uint32_t)b->slots[P_D3D8_BIND_DECL_TEX2D_SMP].arg_id + i,
                           d->tex_2d[i]) ||
            !bind_push_smp(b, (uint32_t)b->slots[P_D3D8_BIND_DECL_TEX2D_SMP].arg_smp_id + i,
                           d->smps[i]) ||
            !bind_push_tex(b, (uint32_t)b->slots[P_D3D8_BIND_DECL_TEXCUBE].arg_id + i,
                           d->tex_cube[i]) ||
            !bind_push_tex(b, (uint32_t)b->slots[P_D3D8_BIND_DECL_TEX3D].arg_id + i,
                           d->tex_3d[i]) ||
            !bind_push_tex(b, (uint32_t)b->slots[P_D3D8_BIND_DECL_TEXCOVER].arg_id + i,
                           d->tex_cover[i])) {
            return 0;
        }
    }
    return 1;
}

int p_d3d8_bind_pack_draw(p_d3d8_bind_t *b, struct bs_core_cmd_enc *enc,
                          const p_d3d8_draw_bind_desc_t *desc, uint32_t *out_heap_off) {
    if (!b || !b->stream || !enc || !desc) return 0;
    bs_buf_id hbuf = p_d3d8_bind_heap_buf(b);
    if (!BS_BUF_ID_IS_VALID(hbuf)) return 0;

    const bs_forge_binding_contract_v1_t *vt = b->deps.tongs_vt;
    uint64_t hlo = BS_HASH_FNV64_SEED;
    uint64_t hhi = BS_HASH_FNV64_SEED ^ 0x9E3779B97F4A7C15ull;
    bs_hash128_bytes(&hlo, &hhi, desc, sizeof(*desc));

    bs_tongs_pass_key_t key;
    (void)bs_mem_zero(b->deps.host_mem, &key, sizeof(key));
    key.handle    = hlo ? hlo : 1ull;
    key.dyn_hash  = hhi;
    key.version   = 1u;
    key.set_idx   = 0u;
    key.dyn_count = b->plan.dyn_count;
    key.tex_epoch = b->tex_epoch;
    key.check_tex = 1u;

    uint32_t desc_off = 0u;
    int hit = (vt->stream_pass_cache_lookup &&
               vt->stream_pass_cache_lookup(b->stream, &key, &desc_off));
    if (!hit) {
        uint32_t need = bind_align_up(b->plan.total_bytes, b->align_bytes);
        if (!bind_alloc_slice(b, need, &desc_off)) return 0;
        if (vt->stream_writer_begin(b->stream, hbuf, desc_off) != BS_TONGS_OK) return 0;
        if (!bind_write_draw_entries(b, desc)) return 0;
        if (vt->stream_writer_flush(b->stream) != BS_TONGS_OK) return 0;
        if (vt->stream_pass_cache_insert) {
            vt->stream_pass_cache_insert(b->stream, &key, desc_off);
        }
    }
    if (vt->table_bind(b->deps.tongs, enc, b->deps.argbuf_slot, hbuf, desc_off) != BS_TONGS_OK) {
        return 0;
    }
    if (out_heap_off) *out_heap_off = desc_off;
    return 1;
}

void p_d3d8_bind_get_layout(const p_d3d8_bind_t *b, bs_tongs_layout_plan_t *out_plan,
                            bs_tongs_slot_out_t out_slots[P_D3D8_BIND_DECL_COUNT]) {
    if (!b) return;
    if (out_plan) *out_plan = b->plan;
    if (out_slots) {
        (void)bs_mem_copy(b->deps.host_mem, out_slots, sizeof(b->slots), b->slots, sizeof(b->slots));
    }
}

void p_d3d8_bind_get_stats(const p_d3d8_bind_t *b, bs_tongs_stats_t *out_stats) {
    if (!out_stats) return;
    (void)bs_mem_zero(b ? b->deps.host_mem : nullptr, out_stats, sizeof(*out_stats));
    if (b && b->deps.tongs && b->deps.tongs_vt && b->deps.tongs_vt->get_stats) {
        b->deps.tongs_vt->get_stats(b->deps.tongs, out_stats);
    }
}
