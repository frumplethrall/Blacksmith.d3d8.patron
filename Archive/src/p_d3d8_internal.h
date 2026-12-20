/*
 * d3d8.patron/src/p_d3d8_internal.h
 * Private pure-C23 internal declarations for d3d8.patron.
 * ZERO mutable globals, ZERO raw libc heap/mem/OS primitives (Bellows + Forge only).
 */
#ifndef P_D3D8_INTERNAL_H
#define P_D3D8_INTERNAL_H

#include "p_d3d8_contract.h"
#include "p_d3d8_bind.h"
#include "p_d3d8_shader_abi.h"

#include "bs_abi_display_metrics.h"
#include "bs_abi_formats.h"
#include "bs_abi_guest_rpc.h"
#include "bs_abi_handles.h"
#include "bs_abi_temper.h"
#include "bs_abi_window_types.h"
#include "bs_bellows_futex.h"
#include "bs_bellows_lock.h"
#include "bs_bellows_mem_ops.h"
#include "bs_core_abi.h"
#include "bs_forge_binding_contract.h"
#include "bs_forge_display_contract.h"
#include "bs_forge_frame_contract.h"
#include "bs_forge_polish_contract.h"
#include "bs_forge_pso_contract.h"
#include "bs_forge_resource_contract.h"
#include "bs_forge_runtime_contract.h"
#include "bs_forge_shader_contract.h"
#include "bs_forge_sync_contract.h"
#include "bs_forge_temper_contract.h"
#include "bs_forge_window_contract.h"
#include "bs_nibbler.h"

#include <stddef.h>
#include <stdint.h>

#define P_D3D8_NIB_DOMAIN "patron.d3d8"

/* Patron-private environment configuration (loaded via bs_forge_env_load_table) */
typedef struct p_d3d8_cfg {
    int      enable_msaa;
    int      cursor_caps;
    int      force_vsync;
    int      disable_vsync;
    int      shader_log;
    uint32_t max_tex_dim_override;
} p_d3d8_cfg_t;

/* Forge P-core async job kinds (bs_forge_services_contract_v1_t::on_async_job) */
enum {
    P_D3D8_JOB_WARMUP_PIPE = 1u,
};

typedef struct p_d3d8_warmup_job {
    p_d3d8_dev_t         *dev;
    p_d3d8_pipe_warmup_t  desc;
} p_d3d8_warmup_job_t;

/* D3D8 Format table entry (immutable constexpr table in p_d3d8_caps.c) */
typedef enum p_d3d8_fmt_conv {
    P_D3D8_CONV_NONE             = 0u,
    P_D3D8_CONV_A4R4G4B4_BGRA8   = 1u,
    P_D3D8_CONV_X4R4G4B4_BGRA8   = 2u,
    P_D3D8_CONV_X8L8V8U8_RGBA16S = 3u,
    P_D3D8_CONV_R8G8B8_BGRA8     = 4u,
    P_D3D8_CONV_R3G3B2_BGRA8     = 5u,
    P_D3D8_CONV_A8R3G3B2_BGRA8   = 6u,
    P_D3D8_CONV_A4L4_RG8         = 7u,
    P_D3D8_CONV_L6V5U5_RGBA16S   = 8u,
    P_D3D8_CONV_YUY2_BGRA8       = 9u,
    P_D3D8_CONV_UYVY_BGRA8       = 10u
} p_d3d8_fmt_conv_t;

#define P_D3D8_FMT_FLAG_TEXTURE   (1u << 0)
#define P_D3D8_FMT_FLAG_RT        (1u << 1)
#define P_D3D8_FMT_FLAG_DS        (1u << 2)
#define P_D3D8_FMT_FLAG_PALETTE   (1u << 3)
#define P_D3D8_FMT_FLAG_ALPHA     (1u << 4)
#define P_D3D8_FMT_FLAG_STENCIL   (1u << 5)
#define P_D3D8_FMT_FLAG_BC        (1u << 6)

/* Swizzle pack helper over canonical bs_swizzle_t (bs_abi_formats.h) */
#define P_D3D8_SWZ_PACK(r, g, b, a) \
    (0x80000000u | ((uint32_t)(r) & 0xFu) | (((uint32_t)(g) & 0xFu) << 4) | \
     (((uint32_t)(b) & 0xFu) << 8) | (((uint32_t)(a) & 0xFu) << 12))
#define P_D3D8_SWZ_IDENT 0u

typedef struct p_d3d8_fmt_info {
    uint32_t d3d_fmt;
    uint32_t mtl_fmt;       /* Apple MTLPixelFormat numeric value */
    uint32_t swizzle_pack;  /* 0 = identity; else P_D3D8_SWZ_PACK(...) */
    uint16_t bs_fmt;        /* Canonical bs_pixel_format_t (bs_abi_formats.h) */
    uint8_t  conv;          /* p_d3d8_fmt_conv_t */
    uint8_t  d3d_bpb;       /* Guest D3D8 bytes per pixel or 4x4 block */
    uint8_t  texel_group;   /* 1 normal, 2 for 4:2:2 YUY2/UYVY */
    uint8_t  flags;         /* P_D3D8_FMT_FLAG_* */
    uint16_t _pad;
} p_d3d8_fmt_info_t;

/* Forward declarations for opaque device modules */
typedef struct p_d3d8_res_mgr    p_d3d8_res_mgr_t;
typedef struct p_d3d8_shader_mgr p_d3d8_shader_mgr_t;
typedef struct p_d3d8_pipe_cache p_d3d8_pipe_cache_t;
typedef struct p_d3d8_state      p_d3d8_state_t;
typedef struct p_d3d8_tess       p_d3d8_tess_t;
typedef struct p_d3d8_draw_ctx   p_d3d8_draw_ctx_t;
typedef struct p_d3d8_rpc        p_d3d8_rpc_t;

struct p_d3d8_dev {
    p_d3d8_ctx_t           *ctx;
    p_d3d8_present_params_t pp;
    p_d3d8_res_mgr_t       *res;
    p_d3d8_shader_mgr_t    *shaders;
    p_d3d8_pipe_cache_t    *pipes;
    p_d3d8_bind_t          *bind;
    p_d3d8_state_t         *state;
    p_d3d8_tess_t          *tess;
    p_d3d8_draw_ctx_t      *draw;
    uint32_t                bb_tex_handle;
    uint32_t                ds_tex_handle;
    uint64_t                commit_seq;
    uint32_t                async_pending;
    uint8_t                 enc_open;
    uint8_t                 _pad[3];
    bs_waitword_t           async_ww;
    struct p_d3d8_dev      *next;
};

struct p_d3d8_ctx {
    bs_forge_services_v1_t                svc;
    const bs_forge_resource_service_v1_t *res_svc;
    const bs_forge_shader_service_v1_t   *shader_svc;
    const bs_forge_pso_service_v1_t      *pso_svc;
    const bs_forge_frame_service_v1_t    *frame_svc;
    const bs_forge_sync_service_v1_t     *sync_svc;
    const bs_forge_display_service_v1_t  *disp_svc;
    const bs_forge_polish_service_v1_t   *polish_svc;
    const bs_forge_temper_service_v1_t   *temper_svc;
    const bs_forge_window_service_v1_t   *win_svc;
    bs_forge_frame_contract_v1_t          frame;
    bs_forge_binding_contract_v1_t        binding;
    bs_forge_shader_contract_v1_t         shader_vt;
    bs_nibbler_t                         *nibbler;
    bs_mem_t                             *host_mem;
    struct bs_anvil                      *anvil;
    struct bs_tongs                      *tongs;
    struct bs_core_cmd_enc               *enc;
    bs_core_caps_t                        core_caps;
    p_d3d8_cfg_t                          cfg;
    p_d3d8_service_v1_t                   pub_svc;
    p_d3d8_rpc_t                         *rpc;
    bs_lock_t                             lock;
    p_d3d8_dev_t                         *devices;
    uint32_t                              next_anvil_slot;
    uint32_t                             *anvil_slot_free;
    uint32_t                              anvil_slot_free_cnt;
    uint32_t                              anvil_slot_free_cap;
    uint32_t                              worker_budget;
    uint32_t                              host_win_w;
    uint32_t                              host_win_h;
    uint32_t                              host_focused;
    uint32_t                              shutting_down;
    uint32_t                              capture_armed;
    uint32_t                              heap_pool_ready;
};

/* Anvil placement-heap transient texture handle (fallback to resource pool on heap full) */
typedef struct p_d3d8_transient_tex {
    bs_tex_id            tex;
    bs_core_heap_alloc_t alloc;
    uint32_t             width;
    uint32_t             height;
    uint32_t             mtl_fmt;
    uint8_t              on_heap;
    uint8_t              _pad[3];
} p_d3d8_transient_tex_t;

/* Helpers implemented across Kind 1-2 modules */
uint64_t p_d3d8_retire_serial(const p_d3d8_ctx_t *ctx);
void     p_d3d8_enc_ensure_open(p_d3d8_dev_t *dev);
uint64_t p_d3d8_submit_primary(p_d3d8_dev_t *dev, int wait_done);
void     p_d3d8_host_display_metrics(const p_d3d8_ctx_t *ctx, uint32_t *out_w,
                                     uint32_t *out_h, uint32_t *out_hz);
int      p_d3d8_submit_warmup_async(p_d3d8_dev_t *dev, const p_d3d8_pipe_warmup_t *desc);
uint32_t p_d3d8_alloc_anvil_slot(p_d3d8_ctx_t *ctx);
void     p_d3d8_free_anvil_slot(p_d3d8_ctx_t *ctx, uint32_t slot);
int      p_d3d8_transient_tex_alloc(p_d3d8_ctx_t *ctx, const bs_core_texture_desc_t *td,
                                    p_d3d8_transient_tex_t *out);
void     p_d3d8_transient_tex_release(p_d3d8_dev_t *dev, p_d3d8_transient_tex_t *t, int gpu_idle);

/* Direct Forge/Anvil/Temper resource & palette manager (p_d3d8_res.c) */
p_d3d8_res_mgr_t *p_d3d8_res_mgr_create(p_d3d8_dev_t *dev);
void              p_d3d8_res_mgr_destroy(p_d3d8_res_mgr_t *mgr);
bs_buf_id         p_d3d8_res_get_gpu_buf(const p_d3d8_res_mgr_t *mgr, uint32_t handle);
bs_tex_id         p_d3d8_res_get_gpu_tex(const p_d3d8_res_mgr_t *mgr, uint32_t handle);
bs_tex_id         p_d3d8_res_get_view_tex(const p_d3d8_res_mgr_t *mgr, uint32_t handle);
bs_tex_id         p_d3d8_res_get_dummy_2d(const p_d3d8_res_mgr_t *mgr);
bs_tex_id         p_d3d8_res_get_dummy_cube(const p_d3d8_res_mgr_t *mgr);
bs_tex_id         p_d3d8_res_get_dummy_3d(const p_d3d8_res_mgr_t *mgr);
bs_smp_id         p_d3d8_res_get_dummy_smp(const p_d3d8_res_mgr_t *mgr);
int               p_d3d8_res_get_tex_meta(const p_d3d8_res_mgr_t *mgr, uint32_t handle,
                                          p_d3d8_tex_desc_t *out_desc,
                                          const p_d3d8_fmt_info_t **out_fmt,
                                          uint32_t *out_anvil_slot);
int               p_d3d8_res_get_buf_info(const p_d3d8_res_mgr_t *mgr, uint32_t handle,
                                          p_d3d8_buf_desc_t *out_desc, uint8_t **out_shadow);
uint64_t          p_d3d8_res_get_tex_ver(const p_d3d8_res_mgr_t *mgr, uint32_t handle);
int               p_d3d8_res_get_cur_palette(const p_d3d8_res_mgr_t *mgr,
                                             p_d3d8_pal_entry_t out[P_D3D8_PALETTE_ENTRIES],
                                             uint64_t *out_ver);

uint32_t p_d3d8_svc_buf_create(p_d3d8_dev_t *dev, const p_d3d8_buf_desc_t *desc);
int      p_d3d8_svc_buf_lock(p_d3d8_dev_t *dev, uint32_t handle, uint32_t offset, uint32_t length,
                             uint32_t flags, void **out_ptr);
int      p_d3d8_svc_buf_unlock(p_d3d8_dev_t *dev, uint32_t handle);
int      p_d3d8_svc_buf_readback(p_d3d8_dev_t *dev, uint32_t handle, uint32_t offset,
                                 void *dst, uint32_t length);
void     p_d3d8_svc_buf_destroy(p_d3d8_dev_t *dev, uint32_t handle);

uint32_t p_d3d8_svc_tex_create(p_d3d8_dev_t *dev, const p_d3d8_tex_desc_t *desc);
int      p_d3d8_svc_tex_upload(p_d3d8_dev_t *dev, uint32_t handle, uint32_t mip, uint32_t slice,
                               const p_d3d8_box_t *box_or_null, const void *src,
                               uint32_t row_pitch, uint32_t slice_pitch);
int      p_d3d8_svc_tex_copy(p_d3d8_dev_t *dev,
                             uint32_t src_h, uint32_t src_mip, uint32_t src_slice,
                             const p_d3d8_box_t *src_box_or_null,
                             uint32_t dst_h, uint32_t dst_mip, uint32_t dst_slice,
                             uint32_t dst_x, uint32_t dst_y, uint32_t dst_z);
int      p_d3d8_svc_tex_readback(p_d3d8_dev_t *dev, uint32_t handle, uint32_t mip, uint32_t slice,
                                 const p_d3d8_box_t *box_or_null, void *dst,
                                 uint32_t row_pitch, uint32_t slice_pitch);
void     p_d3d8_svc_tex_destroy(p_d3d8_dev_t *dev, uint32_t handle);

int      p_d3d8_svc_palette_set(p_d3d8_dev_t *dev, uint32_t num,
                                const p_d3d8_pal_entry_t entries[P_D3D8_PALETTE_ENTRIES]);
int      p_d3d8_svc_palette_get(const p_d3d8_dev_t *dev, uint32_t num,
                                p_d3d8_pal_entry_t out[P_D3D8_PALETTE_ENTRIES]);
int      p_d3d8_svc_palette_set_current(p_d3d8_dev_t *dev, uint32_t num);
uint32_t p_d3d8_svc_palette_get_current(const p_d3d8_dev_t *dev);

/* Pure-C23 D3D8 vs.1.x & ps.1.x bytecode validator/decoder (p_d3d8_shader.c) */
p_d3d8_shader_mgr_t *p_d3d8_shader_mgr_create(p_d3d8_dev_t *dev);
void                 p_d3d8_shader_mgr_destroy(p_d3d8_shader_mgr_t *mgr);
uint32_t             p_d3d8_svc_vs_create(p_d3d8_dev_t *dev, const uint32_t *decl, uint32_t decl_dwords,
                                          const uint32_t *func_or_null, uint32_t func_dwords);
void                 p_d3d8_svc_vs_destroy(p_d3d8_dev_t *dev, uint32_t handle);
uint32_t             p_d3d8_svc_ps_create(p_d3d8_dev_t *dev, const uint32_t *func, uint32_t func_dwords);
void                 p_d3d8_svc_ps_destroy(p_d3d8_dev_t *dev, uint32_t handle);
bs_buf_id            p_d3d8_shader_get_vs_buf(const p_d3d8_shader_mgr_t *mgr, uint32_t handle);
bs_buf_id            p_d3d8_shader_get_ps_buf(const p_d3d8_shader_mgr_t *mgr, uint32_t handle);
int                  p_d3d8_shader_get_vs_layout(const p_d3d8_shader_mgr_t *mgr, uint32_t handle,
                                                 p_d3d8_vtx_layout_t *out_layout, int *out_is_prog);
uint32_t             p_d3d8_shader_get_vs_consts(const p_d3d8_shader_mgr_t *mgr, uint32_t handle,
                                                 p_d3d8_decl_const_t *out_consts, uint32_t cap);
int                  p_d3d8_shader_get_vs_tess(const p_d3d8_shader_mgr_t *mgr, uint32_t handle,
                                               p_d3d8_tess_outs_t *out_tess);
uint32_t             p_d3d8_shader_get_ps_defs(const p_d3d8_shader_mgr_t *mgr, uint32_t handle,
                                               p_d3d8_decl_const_t *out_defs, uint32_t cap);
void                 p_d3d8_shader_get_counts(const p_d3d8_shader_mgr_t *mgr,
                                              uint32_t *out_vs, uint32_t *out_ps);

/* Pipeline, depth-stencil, sampler & Smelter utility cache (p_d3d8_pipe.c) */
enum {
    P_D3D8_PIPE_FFP           = 0u,
    P_D3D8_PIPE_VS_PROG_FFP   = 1u,
    P_D3D8_PIPE_FFP_PS_PROG   = 2u,
    P_D3D8_PIPE_VS_PS_PROG    = 3u,
    P_D3D8_PIPE_PRESENT       = 4u,
    P_D3D8_PIPE_PRESENT_GAMMA = 5u,
    P_D3D8_PIPE_CURSOR        = 6u,
    P_D3D8_PIPE_PALETTE       = 7u,
    P_D3D8_PIPE_BLIT          = 8u,
    P_D3D8_PIPE_SMELTER_CLEAR = 9u,
    P_D3D8_PIPE_FFP_CLIP      = 10u,
    P_D3D8_PIPE_VS_PROG_CLIP  = 11u,
    P_D3D8_PIPE_KIND_COUNT    = 12u
};

typedef struct p_d3d8_pso_key {
    uint32_t color_mtl_fmt;
    uint32_t depth_mtl_fmt;
    uint32_t shader_blend_word;
    uint32_t wrap_bits;
    uint32_t stage_color[8];
    uint32_t stage_alpha[8];
    uint32_t stage_extra[8];
    uint8_t  kind;
    uint8_t  sample_count;
    uint8_t  blend_enable;
    uint8_t  src_blend;
    uint8_t  dst_blend;
    uint8_t  blend_op;
    uint8_t  color_write_mask;
    uint8_t  has_spec;
    uint8_t  texcoords;
    uint8_t  flat;
    uint8_t  lights;
    uint8_t  active_stages;
    uint8_t  alpha_func;
    uint8_t  fs_flags;
    uint8_t  point_sprite;
    uint8_t  clip_planes;
    uint8_t  border_mask;
    uint8_t  w_depth;
    uint8_t  line_pattern;
    uint8_t  line_extend;
    uint8_t  dither_layout;
    uint8_t  _pad[3];
} p_d3d8_pso_key_t;

typedef struct p_d3d8_ds_key {
    uint8_t z_enable;
    uint8_t z_write;
    uint8_t z_func;          /* D3DCMP 1..8 */
    uint8_t stencil_enable;
    uint8_t stencil_fail;    /* D3DSTENCILOP 1..8 */
    uint8_t stencil_zfail;
    uint8_t stencil_pass;
    uint8_t stencil_func;    /* D3DCMP 1..8 */
    uint8_t stencil_rmask;
    uint8_t stencil_wmask;
    uint8_t _pad[2];
} p_d3d8_ds_key_t;

typedef struct p_d3d8_smp_key {
    uint8_t  min_filter;     /* D3DTEXF 1..3 */
    uint8_t  mag_filter;     /* D3DTEXF 1..3 */
    uint8_t  mip_filter;     /* D3DTEXF 0..2 */
    uint8_t  addr_u;         /* D3DTADDRESS 1..5 */
    uint8_t  addr_v;
    uint8_t  addr_w;
    uint8_t  max_aniso;      /* 1..16 */
    uint8_t  border_mode;    /* 0=TransparentBlack, 1=OpaqueBlack, 2=OpaqueWhite */
    uint8_t  alpha0_tex;     /* 1 if texture format hits Apple7+ alpha0 border errata */
    uint8_t  max_mip_level;
    uint16_t _pad;
    uint32_t lod_bias_bits;
} p_d3d8_smp_key_t;

p_d3d8_pipe_cache_t *p_d3d8_pipe_cache_create(p_d3d8_dev_t *dev);
void                 p_d3d8_pipe_cache_destroy(p_d3d8_pipe_cache_t *cache);
bs_pso_id            p_d3d8_pipe_get_pso(p_d3d8_pipe_cache_t *cache, const p_d3d8_pso_key_t *key);
bs_ds_id             p_d3d8_pipe_get_ds(p_d3d8_pipe_cache_t *cache, const p_d3d8_ds_key_t *key);
bs_smp_id            p_d3d8_pipe_get_smp(p_d3d8_pipe_cache_t *cache, const p_d3d8_smp_key_t *key);
bs_cpso_id           p_d3d8_pipe_get_fan_cpso(const p_d3d8_pipe_cache_t *cache);
int                  p_d3d8_svc_get_pipe_stats(const p_d3d8_dev_t *dev, p_d3d8_pipe_stats_t *out);
int                  p_d3d8_svc_warmup_pipeline(p_d3d8_dev_t *dev, const p_d3d8_pipe_warmup_t *desc);

/* D3D8 State Machine, FVF, State Blocks & FFP Uniform Packer (p_d3d8_state.c) */
typedef struct p_d3d8_packed_draw {
    p_d3d8_ffp_vs_u_t  vs_u;
    p_d3d8_ffp_fs_u_t  fs_u;
    p_d3d8_pso_key_t   pso_key;
    p_d3d8_ds_key_t    ds_key;
    p_d3d8_smp_key_t   smp_keys[P_D3D8_MAX_STAGES];
    uint32_t           tex_handles[P_D3D8_MAX_STAGES];
    uint8_t            tex_kinds[P_D3D8_MAX_STAGES]; /* 0=None, 1=2D, 2=Cube, 3=3D */
    uint32_t           stream_vbs[P_D3D8_MAX_STREAMS];
    uint32_t           stream_strides[P_D3D8_MAX_STREAMS];
    uint32_t           ib_handle;
    uint32_t           base_vtx;
    uint32_t           vs_handle; /* 0 = FFP */
    uint32_t           ps_handle; /* 0 = FFP */
    uint32_t           rt_handle;
    uint32_t           ds_handle;
    uint32_t           stencil_ref;
    uint32_t           cull_mode;     /* BS_CORE_CULL_* */
    uint32_t           fill_mode;     /* 1=POINT, 2=WIREFRAME, 3=SOLID */
    uint32_t           blend_mat_cnt; /* 0 = none, else 1..256 */
    uint8_t            vs_is_prog;
    uint8_t            ps_is_prog;
    uint8_t            pretransformed;
    uint8_t            _pad_p;
    p_d3d8_viewport_t  vp;
    p_d3d8_vtx_layout_t layout;
} p_d3d8_packed_draw_t;

p_d3d8_state_t *p_d3d8_state_create(p_d3d8_dev_t *dev);
void            p_d3d8_state_destroy(p_d3d8_state_t *st);
void            p_d3d8_state_reset_defaults(p_d3d8_state_t *st, uint32_t bb_h, uint32_t ds_h,
                                            uint32_t w, uint32_t h, int has_ds);
int             p_d3d8_layout_from_fvf(uint32_t fvf, p_d3d8_vtx_layout_t *out);
void            p_d3d8_mat_identity(p_d3d8_m4_t *out);
void            p_d3d8_mat_mul(const p_d3d8_m4_t *a, const p_d3d8_m4_t *b, p_d3d8_m4_t *out);
void            p_d3d8_mat_normal(const p_d3d8_m4_t *m, p_d3d8_m4_t *out);
int             p_d3d8_mat_inv(const p_d3d8_m4_t *m, p_d3d8_m4_t *out);
void            p_d3d8_mat_xform4(const float v[4], const p_d3d8_m4_t *m, float out[4]);

int             p_d3d8_state_pack_draw(const p_d3d8_dev_t *dev, uint32_t prim_type,
                                       uint32_t override_stride0, p_d3d8_packed_draw_t *out);
void            p_d3d8_state_get_vs_consts(const p_d3d8_state_t *st, float out[P_D3D8_MAX_VS_CONSTS * 4u]);
void            p_d3d8_state_get_ps_consts(const p_d3d8_dev_t *dev, uint32_t ps_handle,
                                           float out[P_D3D8_MAX_PS_CONSTS * 4u]);
uint32_t        p_d3d8_state_build_blend_palette(const p_d3d8_state_t *st, uint32_t count,
                                                 p_d3d8_blend_mat_t *out);
void            p_d3d8_state_merge_clip_status(p_d3d8_state_t *st, uint32_t clip_union,
                                               uint32_t clip_inter);
int             p_d3d8_state_has_custom_gamma(const p_d3d8_state_t *st, p_d3d8_gamma_ramp_t *out);
void            p_d3d8_state_get_targets(const p_d3d8_state_t *st, uint32_t *out_rt, uint32_t *out_ds);
uint32_t        p_d3d8_state_get_rs_raw(const p_d3d8_state_t *st, uint32_t rs);

/* State service callbacks */
int      p_d3d8_svc_set_render_target(p_d3d8_dev_t *dev, uint32_t rt_tex, uint32_t ds_tex);
int      p_d3d8_svc_get_render_target(const p_d3d8_dev_t *dev, uint32_t *out_rt, uint32_t *out_ds);
int      p_d3d8_svc_set_viewport(p_d3d8_dev_t *dev, const p_d3d8_viewport_t *vp);
int      p_d3d8_svc_get_viewport(const p_d3d8_dev_t *dev, p_d3d8_viewport_t *out_vp);
int      p_d3d8_svc_set_render_state(p_d3d8_dev_t *dev, uint32_t state, uint32_t value);
int      p_d3d8_svc_get_render_state(const p_d3d8_dev_t *dev, uint32_t state, uint32_t *out_val);
int      p_d3d8_svc_set_tss(p_d3d8_dev_t *dev, uint32_t stage, uint32_t type, uint32_t value);
int      p_d3d8_svc_get_tss(const p_d3d8_dev_t *dev, uint32_t stage, uint32_t type, uint32_t *out_val);
int      p_d3d8_svc_set_transform(p_d3d8_dev_t *dev, uint32_t state, const p_d3d8_matrix_t *mat);
int      p_d3d8_svc_get_transform(const p_d3d8_dev_t *dev, uint32_t state, p_d3d8_matrix_t *out_mat);
int      p_d3d8_svc_multiply_transform(p_d3d8_dev_t *dev, uint32_t state, const p_d3d8_matrix_t *mat);
int      p_d3d8_svc_set_material(p_d3d8_dev_t *dev, const p_d3d8_material_t *mat);
int      p_d3d8_svc_get_material(const p_d3d8_dev_t *dev, p_d3d8_material_t *out_mat);
int      p_d3d8_svc_set_light(p_d3d8_dev_t *dev, uint32_t index, const p_d3d8_light_t *light);
int      p_d3d8_svc_get_light(const p_d3d8_dev_t *dev, uint32_t index, p_d3d8_light_t *out_light);
int      p_d3d8_svc_light_enable(p_d3d8_dev_t *dev, uint32_t index, uint32_t enable);
int      p_d3d8_svc_get_light_enable(const p_d3d8_dev_t *dev, uint32_t index, uint32_t *out_enable);
int      p_d3d8_svc_set_clip_plane(p_d3d8_dev_t *dev, uint32_t index, const float plane[4]);
int      p_d3d8_svc_get_clip_plane(const p_d3d8_dev_t *dev, uint32_t index, float out_plane[4]);
int      p_d3d8_svc_set_clip_status(p_d3d8_dev_t *dev, const p_d3d8_clip_status_t *st);
int      p_d3d8_svc_get_clip_status(const p_d3d8_dev_t *dev, p_d3d8_clip_status_t *out_st);
int      p_d3d8_svc_set_texture(p_d3d8_dev_t *dev, uint32_t stage, uint32_t tex_handle);
int      p_d3d8_svc_set_stream_source(p_d3d8_dev_t *dev, uint32_t stream, uint32_t vb_handle, uint32_t stride);
int      p_d3d8_svc_set_indices(p_d3d8_dev_t *dev, uint32_t ib_handle, uint32_t base_vtx);
int      p_d3d8_svc_set_vertex_shader(p_d3d8_dev_t *dev, uint32_t fvf_or_handle, uint32_t is_handle);
int      p_d3d8_svc_set_vs_const(p_d3d8_dev_t *dev, uint32_t reg, const float *data, uint32_t vec4_count);
int      p_d3d8_svc_get_vs_const(const p_d3d8_dev_t *dev, uint32_t reg, float *out_data, uint32_t vec4_count);
int      p_d3d8_svc_set_pixel_shader(p_d3d8_dev_t *dev, uint32_t ps_handle);
int      p_d3d8_svc_set_ps_const(p_d3d8_dev_t *dev, uint32_t reg, const float *data, uint32_t vec4_count);
int      p_d3d8_svc_get_ps_const(const p_d3d8_dev_t *dev, uint32_t reg, float *out_data, uint32_t vec4_count);
int      p_d3d8_svc_set_gamma_ramp(p_d3d8_dev_t *dev, const p_d3d8_gamma_ramp_t *ramp);
int      p_d3d8_svc_get_gamma_ramp(const p_d3d8_dev_t *dev, p_d3d8_gamma_ramp_t *out_ramp);
int      p_d3d8_svc_sb_begin(p_d3d8_dev_t *dev);
uint32_t p_d3d8_svc_sb_end(p_d3d8_dev_t *dev);
uint32_t p_d3d8_svc_sb_create(p_d3d8_dev_t *dev, uint32_t sb_type);
int      p_d3d8_svc_sb_apply(p_d3d8_dev_t *dev, uint32_t sb_handle);
int      p_d3d8_svc_sb_capture(p_d3d8_dev_t *dev, uint32_t sb_handle);
void     p_d3d8_svc_sb_delete(p_d3d8_dev_t *dev, uint32_t sb_handle);

/* Pure-C23 Higher-Order Patch Tessellator & CPU ProcessVertices (p_d3d8_tess.c) */
typedef struct p_d3d8_tess_mesh {
    float               *vtx_data;
    uint32_t            *idx_data;
    uint32_t             vtx_count;
    uint32_t             idx_count;
    uint32_t             stride;
    uint32_t             present;
    p_d3d8_vtx_layout_t  layout;
} p_d3d8_tess_mesh_t;

p_d3d8_tess_t *p_d3d8_tess_create(p_d3d8_dev_t *dev);
void           p_d3d8_tess_destroy(p_d3d8_tess_t *t);
int            p_d3d8_tess_eval_rect(p_d3d8_dev_t *dev, uint32_t handle, const float num_segs[4],
                                     const p_d3d8_rectpatch_info_t *info_or_null,
                                     p_d3d8_tess_mesh_t *out);
int            p_d3d8_tess_eval_tri(p_d3d8_dev_t *dev, uint32_t handle, const float num_segs[3],
                                    const p_d3d8_tripatch_info_t *info_or_null,
                                    p_d3d8_tess_mesh_t *out);
int            p_d3d8_tess_eval_npatch(p_d3d8_dev_t *dev, uint32_t prim_type,
                                       const uint32_t *seq, uint32_t seq_cnt,
                                       const void *up_data, uint32_t up_stride,
                                       p_d3d8_tess_mesh_t *out);
void           p_d3d8_svc_delete_patch(p_d3d8_dev_t *dev, uint32_t handle);
int            p_d3d8_svc_process_vertices(p_d3d8_dev_t *dev, uint32_t src_start, uint32_t dst_idx,
                                           uint32_t vtx_count, uint32_t dst_vb_handle, uint32_t flags);

/* Anvil Passes, Clears, Draws, Palette Expansion & Present Engine (p_d3d8_draw.c) */
p_d3d8_draw_ctx_t *p_d3d8_draw_ctx_create(p_d3d8_dev_t *dev);
void               p_d3d8_draw_ctx_destroy(p_d3d8_draw_ctx_t *dc);
void               p_d3d8_draw_flush_pass(p_d3d8_dev_t *dev);
void               p_d3d8_draw_on_tex_destroyed(p_d3d8_dev_t *dev, uint32_t tex_handle);

int p_d3d8_svc_begin_scene(p_d3d8_dev_t *dev);
int p_d3d8_svc_end_scene(p_d3d8_dev_t *dev);
int p_d3d8_svc_reset(p_d3d8_dev_t *dev, const p_d3d8_present_params_t *pp);
int p_d3d8_svc_clear(p_d3d8_dev_t *dev, uint32_t rect_count, const p_d3d8_rect_t *rects,
                     uint32_t flags, uint32_t argb_color, float z, uint32_t stencil);
int p_d3d8_svc_draw_prim(p_d3d8_dev_t *dev, uint32_t prim_type, uint32_t start_vtx, uint32_t prim_count);
int p_d3d8_svc_draw_indexed_prim(p_d3d8_dev_t *dev, uint32_t prim_type, uint32_t min_idx,
                                 uint32_t num_verts, uint32_t start_idx, uint32_t prim_count);
int p_d3d8_svc_draw_prim_up(p_d3d8_dev_t *dev, uint32_t prim_type, uint32_t prim_count,
                            const void *vtx_data, uint32_t stride);
int p_d3d8_svc_draw_indexed_prim_up(p_d3d8_dev_t *dev, uint32_t prim_type, uint32_t min_idx,
                                    uint32_t num_verts, uint32_t prim_count,
                                    const void *idx_data, uint32_t idx_fmt,
                                    const void *vtx_data, uint32_t stride);
int p_d3d8_svc_draw_rect_patch(p_d3d8_dev_t *dev, uint32_t handle, const float num_segs[4],
                               const p_d3d8_rectpatch_info_t *info_or_null);
int p_d3d8_svc_draw_tri_patch(p_d3d8_dev_t *dev, uint32_t handle, const float num_segs[3],
                              const p_d3d8_tripatch_info_t *info_or_null);
int p_d3d8_svc_present(p_d3d8_dev_t *dev, const p_d3d8_rect_t *src_rect,
                       const p_d3d8_rect_t *dst_rect);

/* Format table, row codecs, palette expanders & Temper-backed caps (p_d3d8_caps.c) */
const p_d3d8_fmt_info_t *p_d3d8_fmt_lookup(uint32_t d3d_fmt);
uint32_t                 p_d3d8_fmt_block_dim(const p_d3d8_fmt_info_t *f);
uint32_t                 p_d3d8_fmt_row_bytes(const p_d3d8_ctx_t *ctx_or_null,
                                              const p_d3d8_fmt_info_t *f,
                                              uint32_t width, int is_mtl);
uint32_t                 p_d3d8_fmt_row_count(const p_d3d8_fmt_info_t *f, uint32_t height);
void p_d3d8_fmt_convert_to_mtl(const p_d3d8_fmt_info_t *f, const void *src, uint32_t src_pitch,
                               void *dst, uint32_t dst_pitch, uint32_t width, uint32_t rows);
void p_d3d8_fmt_convert_from_mtl(const p_d3d8_fmt_info_t *f, const void *src, uint32_t src_pitch,
                                 void *dst, uint32_t dst_pitch, uint32_t width, uint32_t rows);
void p_d3d8_pal_expand_p8(const p_d3d8_pal_entry_t entries[P_D3D8_PALETTE_ENTRIES],
                          const uint8_t *indices, uint32_t *out_bgra, size_t count,
                          int palette_alpha);
void p_d3d8_pal_expand_a8p8(const p_d3d8_pal_entry_t entries[P_D3D8_PALETTE_ENTRIES],
                            const uint8_t *texels, uint32_t *out_bgra, size_t count);

int      p_d3d8_svc_get_caps(const p_d3d8_ctx_t *ctx, p_d3d8_caps_t *out_caps);
int      p_d3d8_svc_get_adapter_id(const p_d3d8_ctx_t *ctx, p_d3d8_adapter_id_t *out_id);
uint32_t p_d3d8_svc_enum_modes(const p_d3d8_ctx_t *ctx, p_d3d8_display_mode_t *out, uint32_t cap);
int      p_d3d8_svc_get_display_mode(const p_d3d8_ctx_t *ctx, p_d3d8_display_mode_t *out_mode);
int      p_d3d8_svc_check_device_type(const p_d3d8_ctx_t *ctx, uint32_t disp_fmt,
                                      uint32_t bb_fmt, uint32_t windowed);
int      p_d3d8_svc_check_device_format(const p_d3d8_ctx_t *ctx, uint32_t adapter_fmt,
                                        uint32_t usage, uint32_t rtype, uint32_t fmt);
int      p_d3d8_svc_check_depth_stencil(const p_d3d8_ctx_t *ctx, uint32_t adapter_fmt,
                                        uint32_t rt_fmt, uint32_t ds_fmt);
int      p_d3d8_svc_check_multisample(const p_d3d8_ctx_t *ctx, uint32_t fmt, uint32_t samples);

/* Guest RPC bridge ("guest.rpc.d3d8", p_d3d8_rpc.c) */
p_d3d8_rpc_t                    *p_d3d8_rpc_create(p_d3d8_ctx_t *ctx);
void                             p_d3d8_rpc_destroy(p_d3d8_rpc_t *rpc);
const bs_guest_rpc_service_v1_t *p_d3d8_rpc_get_service(const p_d3d8_rpc_t *rpc);

#endif /* P_D3D8_INTERNAL_H */
