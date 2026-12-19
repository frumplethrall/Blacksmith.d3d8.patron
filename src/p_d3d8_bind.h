/*
 * d3d8.patron/src/p_d3d8_bind.h
 * Opaque Pure-C23 Direct3D 8 Tongs Tier-2 Binding Engine.
 *
 * Owns D3D8's Tier-2 draw Argument Buffer layout (planned via Tongs plan_layout),
 * guard/zero-filled table buffers, 3-frame pre-sliced bs_tongs_stream_t ring with
 * sync-fenced rotation, per-pass descriptor caching, and single-batch packing.
 *
 * ZERO static inline, ZERO mutable globals, ZERO direct Spine/Core imports.
 */
#ifndef P_D3D8_BIND_H
#define P_D3D8_BIND_H

#include "bs_abi_handles.h"
#include "bs_bellows_mem_ops.h"
#include "bs_forge_binding_contract.h"
#include "bs_forge_resource_contract.h"
#include "bs_forge_sync_contract.h"
#include "bs_tongs.h"

#include <stdint.h>

struct bs_core_cmd_enc;

typedef struct p_d3d8_bind p_d3d8_bind_t;

/* Canonical D3D8 Tier-2 draw Argument Buffer declaration indices (planned by Tongs) */
enum {
    P_D3D8_BIND_DECL_STREAMS   = 0u,  /* 8x vertex stream buffers s0..s7 */
    P_D3D8_BIND_DECL_VS_U      = 1u,  /* FfpVertexUniforms (dynamic) */
    P_D3D8_BIND_DECL_FS_U      = 2u,  /* FfpFragmentUniforms (dynamic) */
    P_D3D8_BIND_DECL_VS_C      = 3u,  /* vs.1.x float4[96] constants (dynamic) */
    P_D3D8_BIND_DECL_PS_C      = 4u,  /* ps.1.x float4[8] constants (dynamic) */
    P_D3D8_BIND_DECL_PALETTE   = 5u,  /* FfpBlendMatrix[256] palette */
    P_D3D8_BIND_DECL_LINE      = 6u,  /* 2x line-extend draw params + line indices */
    P_D3D8_BIND_DECL_TEX2D_SMP = 7u,  /* 8x combined 2D texture + sampler */
    P_D3D8_BIND_DECL_TEXCUBE   = 8u,  /* 8x cube textures */
    P_D3D8_BIND_DECL_TEX3D     = 9u,  /* 8x volume 3D textures */
    P_D3D8_BIND_DECL_TEXCOVER  = 10u, /* 8x border coverage 2D textures */
    P_D3D8_BIND_DECL_COUNT     = 11u
};

typedef struct p_d3d8_bind_deps {
    bs_tongs_t                           *tongs;
    const bs_forge_binding_contract_v1_t *tongs_vt;
    const bs_forge_resource_service_v1_t *res_svc;
    const bs_forge_sync_service_v1_t     *sync_svc;
    bs_mem_t                             *host_mem;
    uint32_t                              align_bytes; /* Temper cache_line_bytes (pow2 >= 16) */
    uint32_t                              argbuf_slot; /* ArgumentTable slot (P_D3D8_SLOT_DRAW_ARGBUF) */
    uint64_t                            (*flush_wait_cb)(void *cb_ctx);
    void                                 *cb_ctx;
} p_d3d8_bind_deps_t;

typedef struct p_d3d8_draw_bind_desc {
    bs_buf_id stream_bufs[8];
    uint32_t  stream_offs[8];
    bs_buf_id vs_u_buf;
    uint32_t  vs_u_off;
    bs_buf_id fs_u_buf;
    uint32_t  fs_u_off;
    bs_buf_id vs_c_buf;
    uint32_t  vs_c_off;
    bs_buf_id ps_c_buf;
    uint32_t  ps_c_off;
    bs_buf_id pal_buf;
    uint32_t  pal_off;
    bs_buf_id line_draw_buf;
    uint32_t  line_draw_off;
    bs_buf_id line_idx_buf;
    uint32_t  line_idx_off;
    bs_tex_id tex_2d[8];
    bs_tex_id tex_cube[8];
    bs_tex_id tex_3d[8];
    bs_tex_id tex_cover[8];
    bs_smp_id smps[8];
} p_d3d8_draw_bind_desc_t;

p_d3d8_bind_t *p_d3d8_bind_create(const p_d3d8_bind_deps_t *deps);
void           p_d3d8_bind_destroy(p_d3d8_bind_t *b, uint64_t retire_serial);

bs_buf_id p_d3d8_bind_heap_buf(const p_d3d8_bind_t *b);
bs_buf_id p_d3d8_bind_zero_buf(const p_d3d8_bind_t *b);

void p_d3d8_bind_begin_frame(p_d3d8_bind_t *b, uint32_t frame_index);
void p_d3d8_bind_on_commit(p_d3d8_bind_t *b, uint64_t commit_seq);
void p_d3d8_bind_begin_pass(p_d3d8_bind_t *b);
void p_d3d8_bind_end_pass(p_d3d8_bind_t *b);
void p_d3d8_bind_on_tex_changed(p_d3d8_bind_t *b);
void p_d3d8_bind_ensure_space(p_d3d8_bind_t *b, uint32_t bytes);

int  p_d3d8_bind_alloc_upload(p_d3d8_bind_t *b, const void *data, uint32_t bytes,
                              bs_buf_id *out_buf, uint32_t *out_off);
int  p_d3d8_bind_pack_draw(p_d3d8_bind_t *b, struct bs_core_cmd_enc *enc,
                           const p_d3d8_draw_bind_desc_t *desc, uint32_t *out_heap_off);

void p_d3d8_bind_get_layout(const p_d3d8_bind_t *b, bs_tongs_layout_plan_t *out_plan,
                            bs_tongs_slot_out_t out_slots[P_D3D8_BIND_DECL_COUNT]);
void p_d3d8_bind_get_stats(const p_d3d8_bind_t *b, bs_tongs_stats_t *out_stats);

#endif /* P_D3D8_BIND_H */
