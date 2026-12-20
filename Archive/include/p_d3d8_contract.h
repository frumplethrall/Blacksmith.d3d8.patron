/*
 * d3d8.patron/include/p_d3d8_contract.h
 * Pure-C23 Public Service Contract for Direct3D 8 Patron ("d3d8.v1" / "driver.d3d8").
 *
 * ZERO Metal, Objective-C, Swift, C++, Win32, or Blacksmith internal headers.
 * ZERO static inline functions; ZERO mutable globals.
 */
#ifndef P_D3D8_CONTRACT_H
#define P_D3D8_CONTRACT_H

#include "bs_forge_services_contract.h"
#include "p_d3d8_types.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P_D3D8_ABI_V1        1u
#define P_D3D8_SERVICE_NAME  "d3d8.v1"
#define P_D3D8_CAP_DRIVER    "driver.d3d8"
#define P_D3D8_CAP_GUEST_RPC "guest.rpc.d3d8"

/* Opaque Patron instance and Direct3D 8 device handles. */
typedef struct p_d3d8_ctx p_d3d8_ctx_t;
typedef struct p_d3d8_dev p_d3d8_dev_t;

typedef struct p_d3d8_service_v1 {
    uint32_t      size;
    uint32_t      abi_version; /* P_D3D8_ABI_V1 */
    p_d3d8_ctx_t *ctx;

    /* Temper-backed adapter, caps, format & display-mode queries */
    int      (*get_caps)(const p_d3d8_ctx_t *ctx, p_d3d8_caps_t *out_caps);
    int      (*get_adapter_id)(const p_d3d8_ctx_t *ctx, p_d3d8_adapter_id_t *out_id);
    uint32_t (*enum_modes)(const p_d3d8_ctx_t *ctx, p_d3d8_display_mode_t *out, uint32_t cap);
    int      (*get_display_mode)(const p_d3d8_ctx_t *ctx, p_d3d8_display_mode_t *out_mode);
    int      (*check_device_type)(const p_d3d8_ctx_t *ctx, uint32_t disp_fmt,
                                  uint32_t bb_fmt, uint32_t windowed);
    int      (*check_device_format)(const p_d3d8_ctx_t *ctx, uint32_t adapter_fmt,
                                    uint32_t usage, uint32_t rtype, uint32_t fmt);
    int      (*check_depth_stencil)(const p_d3d8_ctx_t *ctx, uint32_t adapter_fmt,
                                    uint32_t rt_fmt, uint32_t ds_fmt);
    int      (*check_multisample)(const p_d3d8_ctx_t *ctx, uint32_t fmt, uint32_t samples);

    /* Device lifecycle */
    p_d3d8_dev_t *(*device_create)(p_d3d8_ctx_t *ctx, const p_d3d8_present_params_t *pp);
    void          (*device_destroy)(p_d3d8_dev_t *dev);
    uint32_t      (*device_get_backbuffer)(const p_d3d8_dev_t *dev);
    uint32_t      (*device_get_depth_stencil)(const p_d3d8_dev_t *dev);

    /* Direct Forge/Anvil/Temper buffer lifecycle */
    uint32_t (*buf_create)(p_d3d8_dev_t *dev, const p_d3d8_buf_desc_t *desc);
    int      (*buf_lock)(p_d3d8_dev_t *dev, uint32_t handle, uint32_t offset, uint32_t length,
                         uint32_t flags, void **out_ptr);
    int      (*buf_unlock)(p_d3d8_dev_t *dev, uint32_t handle);
    int      (*buf_readback)(p_d3d8_dev_t *dev, uint32_t handle, uint32_t offset,
                             void *dst, uint32_t length);
    void     (*buf_destroy)(p_d3d8_dev_t *dev, uint32_t handle);

    /* Direct Forge/Anvil/Temper 2D/Cube/3D/MSAA/DS texture lifecycle */
    uint32_t (*tex_create)(p_d3d8_dev_t *dev, const p_d3d8_tex_desc_t *desc);
    int      (*tex_upload)(p_d3d8_dev_t *dev, uint32_t handle, uint32_t mip, uint32_t slice,
                           const p_d3d8_box_t *box_or_null, const void *src,
                           uint32_t row_pitch, uint32_t slice_pitch);
    int      (*tex_copy)(p_d3d8_dev_t *dev,
                         uint32_t src_h, uint32_t src_mip, uint32_t src_slice,
                         const p_d3d8_box_t *src_box_or_null,
                         uint32_t dst_h, uint32_t dst_mip, uint32_t dst_slice,
                         uint32_t dst_x, uint32_t dst_y, uint32_t dst_z);
    int      (*tex_readback)(p_d3d8_dev_t *dev, uint32_t handle, uint32_t mip, uint32_t slice,
                             const p_d3d8_box_t *box_or_null, void *dst,
                             uint32_t row_pitch, uint32_t slice_pitch);
    void     (*tex_destroy)(p_d3d8_dev_t *dev, uint32_t handle);

    /* D3D8 Palettes (P8 / A8P8, 65,536-slot sparse table) */
    int      (*palette_set)(p_d3d8_dev_t *dev, uint32_t num,
                            const p_d3d8_pal_entry_t entries[P_D3D8_PALETTE_ENTRIES]);
    int      (*palette_get)(const p_d3d8_dev_t *dev, uint32_t num,
                            p_d3d8_pal_entry_t out[P_D3D8_PALETTE_ENTRIES]);
    int      (*palette_set_current)(p_d3d8_dev_t *dev, uint32_t num);
    uint32_t (*palette_get_current)(const p_d3d8_dev_t *dev);

    /* D3D8 Shaders (vs.1.0/1.1 decl+bytecode & ps.1.0-1.4 bytecode) */
    uint32_t (*vs_create)(p_d3d8_dev_t *dev, const uint32_t *decl, uint32_t decl_dwords,
                          const uint32_t *func_or_null, uint32_t func_dwords);
    void     (*vs_destroy)(p_d3d8_dev_t *dev, uint32_t handle);
    uint32_t (*ps_create)(p_d3d8_dev_t *dev, const uint32_t *func, uint32_t func_dwords);
    void     (*ps_destroy)(p_d3d8_dev_t *dev, uint32_t handle);

    /* Pipeline, depth-stencil & sampler cache diagnostics / prewarm */
    int      (*get_pipe_stats)(const p_d3d8_dev_t *dev, p_d3d8_pipe_stats_t *out);
    int      (*warmup_pipeline)(p_d3d8_dev_t *dev, const p_d3d8_pipe_warmup_t *desc);

    /* D3D8 Scene, Render State, Transforms, Lights, Streams & State Blocks */
    int  (*begin_scene)(p_d3d8_dev_t *dev);
    int  (*end_scene)(p_d3d8_dev_t *dev);
    int  (*reset)(p_d3d8_dev_t *dev, const p_d3d8_present_params_t *pp);
    int  (*set_render_target)(p_d3d8_dev_t *dev, uint32_t rt_tex, uint32_t ds_tex);
    int  (*get_render_target)(const p_d3d8_dev_t *dev, uint32_t *out_rt, uint32_t *out_ds);
    int  (*set_viewport)(p_d3d8_dev_t *dev, const p_d3d8_viewport_t *vp);
    int  (*get_viewport)(const p_d3d8_dev_t *dev, p_d3d8_viewport_t *out_vp);
    int  (*set_render_state)(p_d3d8_dev_t *dev, uint32_t state, uint32_t value);
    int  (*get_render_state)(const p_d3d8_dev_t *dev, uint32_t state, uint32_t *out_val);
    int  (*set_tss)(p_d3d8_dev_t *dev, uint32_t stage, uint32_t type, uint32_t value);
    int  (*get_tss)(const p_d3d8_dev_t *dev, uint32_t stage, uint32_t type, uint32_t *out_val);
    int  (*set_transform)(p_d3d8_dev_t *dev, uint32_t state, const p_d3d8_matrix_t *mat);
    int  (*get_transform)(const p_d3d8_dev_t *dev, uint32_t state, p_d3d8_matrix_t *out_mat);
    int  (*multiply_transform)(p_d3d8_dev_t *dev, uint32_t state, const p_d3d8_matrix_t *mat);
    int  (*set_material)(p_d3d8_dev_t *dev, const p_d3d8_material_t *mat);
    int  (*get_material)(const p_d3d8_dev_t *dev, p_d3d8_material_t *out_mat);
    int  (*set_light)(p_d3d8_dev_t *dev, uint32_t index, const p_d3d8_light_t *light);
    int  (*get_light)(const p_d3d8_dev_t *dev, uint32_t index, p_d3d8_light_t *out_light);
    int  (*light_enable)(p_d3d8_dev_t *dev, uint32_t index, uint32_t enable);
    int  (*get_light_enable)(const p_d3d8_dev_t *dev, uint32_t index, uint32_t *out_enable);
    int  (*set_clip_plane)(p_d3d8_dev_t *dev, uint32_t index, const float plane[4]);
    int  (*get_clip_plane)(const p_d3d8_dev_t *dev, uint32_t index, float out_plane[4]);
    int  (*set_clip_status)(p_d3d8_dev_t *dev, const p_d3d8_clip_status_t *st);
    int  (*get_clip_status)(const p_d3d8_dev_t *dev, p_d3d8_clip_status_t *out_st);
    int  (*set_texture)(p_d3d8_dev_t *dev, uint32_t stage, uint32_t tex_handle);
    int  (*set_stream_source)(p_d3d8_dev_t *dev, uint32_t stream, uint32_t vb_handle, uint32_t stride);
    int  (*set_indices)(p_d3d8_dev_t *dev, uint32_t ib_handle, uint32_t base_vtx);
    int  (*set_vertex_shader)(p_d3d8_dev_t *dev, uint32_t fvf_or_handle, uint32_t is_handle);
    int  (*set_vs_const)(p_d3d8_dev_t *dev, uint32_t reg, const float *data, uint32_t vec4_count);
    int  (*get_vs_const)(const p_d3d8_dev_t *dev, uint32_t reg, float *out_data, uint32_t vec4_count);
    int  (*set_pixel_shader)(p_d3d8_dev_t *dev, uint32_t ps_handle);
    int  (*set_ps_const)(p_d3d8_dev_t *dev, uint32_t reg, const float *data, uint32_t vec4_count);
    int  (*get_ps_const)(const p_d3d8_dev_t *dev, uint32_t reg, float *out_data, uint32_t vec4_count);
    int  (*set_gamma_ramp)(p_d3d8_dev_t *dev, const p_d3d8_gamma_ramp_t *ramp);
    int  (*get_gamma_ramp)(const p_d3d8_dev_t *dev, p_d3d8_gamma_ramp_t *out_ramp);

    /* State blocks */
    int      (*sb_begin)(p_d3d8_dev_t *dev);
    uint32_t (*sb_end)(p_d3d8_dev_t *dev);
    uint32_t (*sb_create)(p_d3d8_dev_t *dev, uint32_t sb_type);
    int      (*sb_apply)(p_d3d8_dev_t *dev, uint32_t sb_handle);
    int      (*sb_capture)(p_d3d8_dev_t *dev, uint32_t sb_handle);
    void     (*sb_delete)(p_d3d8_dev_t *dev, uint32_t sb_handle);

    /* Clears, Draws, Patches, CPU ProcessVertices & Presentation */
    int (*clear)(p_d3d8_dev_t *dev, uint32_t rect_count, const p_d3d8_rect_t *rects,
                 uint32_t flags, uint32_t argb_color, float z, uint32_t stencil);
    int (*draw_prim)(p_d3d8_dev_t *dev, uint32_t prim_type, uint32_t start_vtx, uint32_t prim_count);
    int (*draw_indexed_prim)(p_d3d8_dev_t *dev, uint32_t prim_type, uint32_t min_idx,
                             uint32_t num_verts, uint32_t start_idx, uint32_t prim_count);
    int (*draw_prim_up)(p_d3d8_dev_t *dev, uint32_t prim_type, uint32_t prim_count,
                        const void *vtx_data, uint32_t stride);
    int (*draw_indexed_prim_up)(p_d3d8_dev_t *dev, uint32_t prim_type, uint32_t min_idx,
                                uint32_t num_verts, uint32_t prim_count,
                                const void *idx_data, uint32_t idx_fmt,
                                const void *vtx_data, uint32_t stride);
    int (*draw_rect_patch)(p_d3d8_dev_t *dev, uint32_t handle, const float num_segs[4],
                           const p_d3d8_rectpatch_info_t *info_or_null);
    int (*draw_tri_patch)(p_d3d8_dev_t *dev, uint32_t handle, const float num_segs[3],
                          const p_d3d8_tripatch_info_t *info_or_null);
    void (*delete_patch)(p_d3d8_dev_t *dev, uint32_t handle);
    int (*process_vertices)(p_d3d8_dev_t *dev, uint32_t src_start, uint32_t dst_idx,
                            uint32_t vtx_count, uint32_t dst_vb_handle, uint32_t flags);
    int (*present)(p_d3d8_dev_t *dev, const p_d3d8_rect_t *src_rect,
                   const p_d3d8_rect_t *dst_rect);
} p_d3d8_service_v1_t;

/* Sole Patron entry contract (wrapped by SDK p_plugin_entry.c -> bs_forge_plugin_get_abi_v1). */
const bs_forge_services_contract_v1_t *p_d3d8_get_contract_v1(void);

#ifdef __cplusplus
}
#endif

#endif /* P_D3D8_CONTRACT_H */
