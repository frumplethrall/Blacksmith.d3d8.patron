/*
 * d3d8.patron/include/p_d3d8_wire.h
 * Pure-C23 fixed-layout POD wire contract shared between 32-bit i386 d3d8.dll
 * and the macOS arm64 d3d8.patron host over Blacksmith Guest RPC.
 *
 * ZERO static inline, ZERO C++ types, ZERO Win32/Metal/OS dependencies.
 */
#ifndef P_D3D8_WIRE_H
#define P_D3D8_WIRE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P_D3D8_WIRE_VERSION  1u
#define P_D3D8_CAP_DRIVER    "driver.d3d8"
#define P_D3D8_CAP_GUEST_RPC "guest.rpc.d3d8"

/* Official Microsoft DirectX 8.0 and DirectX 8.1 D3D_SDK_VERSION values. */
#define P_D3D8_SDK_VER_80    120u
#define P_D3D8_SDK_VER_81    220u

/* Direct3D 8 shader model version tokens (D3DPS_VERSION / D3DVS_VERSION). */
#define P_D3D8_VS_1_1_TOKEN  0xFFFE0101u
#define P_D3D8_PS_1_3_TOKEN  0xFFFF0103u
#define P_D3D8_PS_1_4_TOKEN  0xFFFF0104u

/* Portable status codes translated on the PE side into HRESULT values. */
#define P_D3D8_OK            0
#define P_D3D8_ERR_INVALID   (-1)
#define P_D3D8_ERR_NOMEM     (-2)
#define P_D3D8_ERR_NOTAVAIL  (-3)
#define P_D3D8_ERR_UNSUPP    (-4)
#define P_D3D8_ERR_DEVLOST   (-5)

/*
 * Reserved Guest RPC sub-opcode ranges:
 *   1..9   : Kind 2 core bridge diagnostics & batch verification
 *   10..19 : Kind 3 adapter, caps, display-mode & format queries
 *   20..29 : Kind 3 device/swapchain lifecycle, reset & present
 *   30..49 : Kind 4 buffers, textures, surfaces & 8-bit palettes
 *   50..59 : Kind 5 vertex/pixel shaders (Smelter AIR)
 *   60..99 : Kind 6 render state, TSS, state blocks, draws & patches
 */
enum p_d3d8_wire_op {
    P_D3D8_OP_NONE              = 0u,
    P_D3D8_OP_PING              = 1u,
    P_D3D8_OP_BATCH_NOOP        = 2u,
    P_D3D8_OP_GET_CAPS          = 10u,
    P_D3D8_OP_GET_ADAPTER_ID    = 11u,
    P_D3D8_OP_GET_MODE_COUNT    = 12u,
    P_D3D8_OP_ENUM_MODE         = 13u,
    P_D3D8_OP_GET_CUR_MODE      = 14u,
    P_D3D8_OP_CHECK_DEV_TYPE    = 15u,
    P_D3D8_OP_CHECK_DEV_FMT     = 16u,
    P_D3D8_OP_CHECK_DEPTH_MATCH = 17u,
    P_D3D8_OP_CHECK_MULTISAMPLE = 18u,
    P_D3D8_OP_DEV_CREATE        = 20u,
    P_D3D8_OP_DEV_DESTROY       = 21u,
    P_D3D8_OP_DEV_RESET         = 22u,
    P_D3D8_OP_DEV_PRESENT       = 23u,
    P_D3D8_OP_DEV_SET_GAMMA     = 24u,
    P_D3D8_OP_DEV_GET_GAMMA     = 25u,
    P_D3D8_OP_SWAPCHAIN_CREATE  = 26u,
    P_D3D8_OP_SWAPCHAIN_DESTROY = 27u,
    P_D3D8_OP_SWAPCHAIN_PRESENT = 28u,
    P_D3D8_OP_BUF_CREATE        = 30u,
    P_D3D8_OP_BUF_DESTROY       = 31u,
    P_D3D8_OP_BUF_UPLOAD        = 32u,
    P_D3D8_OP_TEX_CREATE        = 33u,
    P_D3D8_OP_TEX_DESTROY       = 34u,
    P_D3D8_OP_TEX_UPLOAD        = 35u,
    P_D3D8_OP_TEX_COPY_RECTS    = 36u,
    P_D3D8_OP_PALETTE_SET       = 37u,
    P_D3D8_OP_PALETTE_GET       = 38u,
    P_D3D8_OP_PALETTE_BIND      = 39u,
    P_D3D8_OP_RT_SET            = 40u,
    P_D3D8_OP_VS_CREATE         = 45u,
    P_D3D8_OP_VS_DESTROY        = 46u,
    P_D3D8_OP_PS_CREATE         = 47u,
    P_D3D8_OP_PS_DESTROY        = 48u,
    P_D3D8_OP_VS_SET_CONST      = 49u,
    P_D3D8_OP_VS_GET_CONST      = 50u,
    P_D3D8_OP_PS_SET_CONST      = 51u,
    P_D3D8_OP_PS_GET_CONST      = 52u,
    P_D3D8_OP_VS_BIND           = 53u,
    P_D3D8_OP_PS_BIND           = 54u,
    P_D3D8_OP_SHADER_WARM       = 55u,
    P_D3D8_OP_SCENE_BEGIN       = 60u,
    P_D3D8_OP_SCENE_END         = 61u,
    P_D3D8_OP_CLEAR             = 62u,
    P_D3D8_OP_RS_SET            = 63u,
    P_D3D8_OP_RS_GET            = 64u,
    P_D3D8_OP_TSS_SET           = 65u,
    P_D3D8_OP_TSS_GET           = 66u,
    P_D3D8_OP_XFORM_SET         = 67u,
    P_D3D8_OP_XFORM_GET         = 68u,
    P_D3D8_OP_VIEWPORT_SET      = 69u,
    P_D3D8_OP_VIEWPORT_GET      = 70u,
    P_D3D8_OP_MATERIAL_SET      = 71u,
    P_D3D8_OP_MATERIAL_GET      = 72u,
    P_D3D8_OP_LIGHT_SET         = 73u,
    P_D3D8_OP_LIGHT_GET         = 74u,
    P_D3D8_OP_LIGHT_ENABLE      = 75u,
    P_D3D8_OP_CLIP_PLANE_SET    = 76u,
    P_D3D8_OP_CLIP_PLANE_GET    = 77u,
    P_D3D8_OP_TEX_BIND          = 78u,
    P_D3D8_OP_STREAM_SET        = 79u,
    P_D3D8_OP_INDICES_SET       = 80u,
    P_D3D8_OP_SB_CMD            = 81u,
    P_D3D8_OP_DRAW_PRIM         = 82u,
    P_D3D8_OP_DRAW_INDEXED      = 83u,
    P_D3D8_OP_DRAW_PRIM_UP      = 84u,
    P_D3D8_OP_DRAW_INDEXED_UP   = 85u,
    P_D3D8_OP_PROCESS_VERTICES  = 86u,
    P_D3D8_OP_PATCH_DRAW        = 87u,
    P_D3D8_OP_READBACK_RT       = 88u,
    P_D3D8_OP_MAX               = 100u
};

/* Official DirectX 8.0 / 8.1 D3DFORMAT enum values (portable, OS-neutral). */
#define P_D3D8_FMT_UNKNOWN      0u
#define P_D3D8_FMT_R8G8B8       20u
#define P_D3D8_FMT_A8R8G8B8     21u
#define P_D3D8_FMT_X8R8G8B8     22u
#define P_D3D8_FMT_R5G6B5       23u
#define P_D3D8_FMT_X1R5G5B5     24u
#define P_D3D8_FMT_A1R5G5B5     25u
#define P_D3D8_FMT_A4R4G4B4     26u
#define P_D3D8_FMT_R3G3B2       27u
#define P_D3D8_FMT_A8           28u
#define P_D3D8_FMT_A8R3G3B2     29u
#define P_D3D8_FMT_X4R4G4B4     30u
#define P_D3D8_FMT_A2B10G10R10  31u
#define P_D3D8_FMT_G16R16       34u
#define P_D3D8_FMT_A8P8         40u
#define P_D3D8_FMT_P8           41u
#define P_D3D8_FMT_L8           50u
#define P_D3D8_FMT_A8L8         51u
#define P_D3D8_FMT_A4L4         52u
#define P_D3D8_FMT_V8U8         60u
#define P_D3D8_FMT_L6V5U5       61u
#define P_D3D8_FMT_X8L8V8U8     62u
#define P_D3D8_FMT_Q8W8V8U8     63u
#define P_D3D8_FMT_V16U16       64u
#define P_D3D8_FMT_W11V11U10    65u
#define P_D3D8_FMT_A2W10V10U10  67u
#define P_D3D8_FMT_UYVY         0x59565955u
#define P_D3D8_FMT_YUY2         0x32595559u
#define P_D3D8_FMT_DXT1         0x31545844u
#define P_D3D8_FMT_DXT2         0x32545844u
#define P_D3D8_FMT_DXT3         0x33545844u
#define P_D3D8_FMT_DXT4         0x34545844u
#define P_D3D8_FMT_DXT5         0x35545844u
#define P_D3D8_FMT_D16_LOCKABLE 70u
#define P_D3D8_FMT_D32          71u
#define P_D3D8_FMT_D15S1        73u
#define P_D3D8_FMT_D24S8        75u
#define P_D3D8_FMT_D24X8        77u
#define P_D3D8_FMT_D24X4S4      79u
#define P_D3D8_FMT_D16          80u
#define P_D3D8_FMT_VERTEXDATA   100u
#define P_D3D8_FMT_INDEX16      101u
#define P_D3D8_FMT_INDEX32      102u

/* Portable DX8 usage, resource type, and device type constants. */
#define P_D3D8_USAGE_RENDERTARGET 0x00000001u
#define P_D3D8_USAGE_DEPTHSTENCIL 0x00000002u
#define P_D3D8_USAGE_DYNAMIC      0x00000200u
#define P_D3D8_RTYPE_SURFACE      1u
#define P_D3D8_RTYPE_VOLUME       2u
#define P_D3D8_RTYPE_TEXTURE      3u
#define P_D3D8_RTYPE_VOLUMETEX    4u
#define P_D3D8_RTYPE_CUBETEX      5u
#define P_D3D8_RTYPE_VBUFFER      6u
#define P_D3D8_RTYPE_IBUFFER      7u
#define P_D3D8_DEVTYPE_HAL        1u
#define P_D3D8_DEVTYPE_REF        2u
#define P_D3D8_DEVTYPE_SW         3u

/* Portable DX8 memory pool, lock flag, and texture kind constants. */
#define P_D3D8_POOL_DEFAULT       0u
#define P_D3D8_POOL_MANAGED       1u
#define P_D3D8_POOL_SYSTEMMEM     2u
#define P_D3D8_LOCK_READONLY      0x00000010u
#define P_D3D8_LOCK_NOOVERWRITE   0x00001000u
#define P_D3D8_LOCK_DISCARD       0x00002000u
#define P_D3D8_TEX_KIND_2D        0u
#define P_D3D8_TEX_KIND_CUBE      1u
#define P_D3D8_TEX_KIND_VOLUME    2u
#define P_D3D8_TEX_KIND_SURFACE   3u

/* Sub-op 1: synchronous bridge handshake & DX8.0/8.1 capability probe. */
typedef struct p_d3d8_wire_ping_req {
    uint32_t sdk_version; /* P_D3D8_SDK_VER_80 (120) or P_D3D8_SDK_VER_81 (220) */
    uint32_t nonce;       /* Caller echo nonce */
} p_d3d8_wire_ping_req_t;

typedef struct p_d3d8_wire_ping_rep {
    int32_t  status;           /* P_D3D8_OK on valid sdk_version */
    uint32_t wire_version;     /* P_D3D8_WIRE_VERSION */
    uint32_t echo_nonce;       /* Echoed request nonce */
    uint32_t max_vs_token;     /* P_D3D8_VS_1_1_TOKEN */
    uint32_t max_ps_token;     /* P_D3D8_PS_1_3_TOKEN (DX8.0) or P_D3D8_PS_1_4_TOKEN (DX8.1) */
    uint32_t batch_noop_count; /* Cumulative batched P_D3D8_OP_BATCH_NOOP count */
    uint64_t temper_gpu_bytes; /* Live Temper VRAM budget (0 if headless/unbound) */
} p_d3d8_wire_ping_rep_t;

/* Sub-op 2: fire-and-forget batched packet used to verify 64 KiB batch ring ordering. */
typedef struct p_d3d8_wire_noop_req {
    uint32_t delta;
    uint32_t reserved;
} p_d3d8_wire_noop_req_t;

/* Group A (10..18): adapter identity, display modes, caps & format checks. */
typedef struct p_d3d8_wire_status_rep {
    int32_t  status;
    uint32_t value;
} p_d3d8_wire_status_rep_t;

typedef struct p_d3d8_wire_caps_req {
    uint32_t sdk_version;
    uint32_t adapter;
    uint32_t dev_type;
    uint32_t reserved;
} p_d3d8_wire_caps_req_t;

typedef struct p_d3d8_wire_caps_rep {
    int32_t  status;
    uint32_t dev_type;
    uint32_t adapter;
    uint32_t caps;
    uint32_t caps2;
    uint32_t dev_caps;
    uint32_t prim_misc_caps;
    uint32_t raster_caps;
    uint32_t zcmp_caps;
    uint32_t src_blend_caps;
    uint32_t dst_blend_caps;
    uint32_t alpha_cmp_caps;
    uint32_t shade_caps;
    uint32_t tex_caps;
    uint32_t tex_filter_caps;
    uint32_t cube_filter_caps;
    uint32_t vol_filter_caps;
    uint32_t tex_addr_caps;
    uint32_t vol_addr_caps;
    uint32_t line_caps;
    uint32_t max_tex_w;
    uint32_t max_tex_h;
    uint32_t max_vol_ext;
    uint32_t max_tex_repeat;
    uint32_t max_tex_aspect;
    uint32_t max_aniso;
    uint32_t stencil_caps;
    uint32_t fvf_caps;
    uint32_t tex_op_caps;
    uint32_t max_tex_blend_stages;
    uint32_t max_simul_tex;
    uint32_t vtx_proc_caps;
    uint32_t max_active_lights;
    uint32_t max_clip_planes;
    uint32_t max_vtx_blend_mats;
    uint32_t max_vtx_blend_idx;
    uint32_t max_prim_count;
    uint32_t max_vertex_index;
    uint32_t max_streams;
    uint32_t max_stream_stride;
    uint32_t vs_version;
    uint32_t max_vs_consts;
    uint32_t ps_version;
    float    max_ps_value;
    float    max_point_size;
    float    max_vertex_w;
} p_d3d8_wire_caps_rep_t;

typedef struct p_d3d8_wire_adapter_id_rep {
    int32_t  status;
    uint32_t reserved0;
    char     driver[64];
    char     description[128];
    uint64_t driver_version;
    uint32_t vendor_id;
    uint32_t device_id;
    uint32_t subsys_id;
    uint32_t revision;
    uint32_t whql_level;
    uint32_t reserved1;
    uint8_t  dev_guid[16];
} p_d3d8_wire_adapter_id_rep_t;

typedef struct p_d3d8_wire_mode {
    uint32_t width, height, refresh_hz, format;
} p_d3d8_wire_mode_t;

typedef struct p_d3d8_wire_mode_req {
    uint32_t adapter, mode_idx;
} p_d3d8_wire_mode_req_t;

typedef struct p_d3d8_wire_mode_rep {
    int32_t            status;
    uint32_t           reserved;
    p_d3d8_wire_mode_t mode;
} p_d3d8_wire_mode_rep_t;

typedef struct p_d3d8_wire_check_req {
    uint32_t adapter, dev_type, fmt_a, fmt_b;
    uint32_t usage, rtype, windowed, msaa;
} p_d3d8_wire_check_req_t;

/* Group B (20..28): device & swapchain creation, reset, present, gamma ramp. */
typedef struct p_d3d8_wire_pp {
    uint32_t bb_width, bb_height, bb_format, bb_count;
    uint32_t msaa_type, swap_effect, windowed, auto_ds;
    uint32_t auto_ds_fmt, flags, refresh_hz, present_interval;
    uint64_t hwnd;
    uint32_t pad[2];
} p_d3d8_wire_pp_t;

typedef struct p_d3d8_wire_dev_create_req {
    uint32_t         sdk_version, adapter, dev_type, behavior_flags;
    p_d3d8_wire_pp_t pp;
} p_d3d8_wire_dev_create_req_t;

typedef struct p_d3d8_wire_dev_rep {
    int32_t          status;
    uint32_t         dev_h, sc_h, bb_h, ds_h, reserved;
    p_d3d8_wire_pp_t resolved_pp;
} p_d3d8_wire_dev_rep_t;

typedef struct p_d3d8_wire_dev_reset_req {
    uint32_t         dev_h, reserved;
    p_d3d8_wire_pp_t pp;
} p_d3d8_wire_dev_reset_req_t;

typedef struct p_d3d8_wire_handle_req {
    uint32_t dev_h, obj_h;
} p_d3d8_wire_handle_req_t;

typedef struct p_d3d8_wire_rect {
    int32_t left, top, right, bottom;
} p_d3d8_wire_rect_t;

typedef struct p_d3d8_wire_present_req {
    uint32_t           dev_h, sc_h, has_src_rect, has_dst_rect;
    p_d3d8_wire_rect_t src_rect, dst_rect;
    uint64_t           override_hwnd;
} p_d3d8_wire_present_req_t;

typedef struct p_d3d8_wire_gamma {
    uint32_t dev_h, sc_h, flags, reserved;
    uint16_t red[256];
    uint16_t green[256];
    uint16_t blue[256];
} p_d3d8_wire_gamma_t;

/* Group C (30..40): buffers, 2D/Cube/Volume textures, copies, palettes & RT bind. */
typedef struct p_d3d8_wire_res_rep {
    int32_t  status;
    uint32_t handle, resolved_levels, reserved;
} p_d3d8_wire_res_rep_t;

typedef struct p_d3d8_wire_buf_create_req {
    uint32_t dev_h, byte_size, usage, fvf;
    uint32_t format, pool, is_index, reserved;
} p_d3d8_wire_buf_create_req_t;

typedef struct p_d3d8_wire_buf_upload_req {
    uint64_t data_ptr; /* qword 0: zero-copy BS_WPB_PTR_MASK_IN(0u) guest pointer */
    uint32_t dev_h, buf_h, offset, byte_size;
    uint32_t lock_flags, reserved;
} p_d3d8_wire_buf_upload_req_t;

typedef struct p_d3d8_wire_tex_create_req {
    uint32_t dev_h, kind, width, height;
    uint32_t depth, levels, usage, format;
    uint32_t pool, msaa, lockable, reserved;
} p_d3d8_wire_tex_create_req_t;

typedef struct p_d3d8_wire_tex_upload_req {
    uint64_t data_ptr; /* qword 0: zero-copy BS_WPB_PTR_MASK_IN(0u) guest pointer */
    uint32_t dev_h, tex_h, mip, slice;
    uint32_t x, y, width, height;
    uint32_t row_pitch, byte_size, flags, reserved;
} p_d3d8_wire_tex_upload_req_t;

typedef struct p_d3d8_wire_tex_copy_req {
    uint32_t dev_h, src_h, dst_h, flags;
    uint32_t src_mip, src_slice, dst_mip, dst_slice;
    uint32_t src_x, src_y, dst_x, dst_y;
    uint32_t width, height;
} p_d3d8_wire_tex_copy_req_t;

typedef struct p_d3d8_wire_palette {
    uint32_t dev_h, palette_idx, flags, reserved;
    uint32_t entries[256];
} p_d3d8_wire_palette_t;

typedef struct p_d3d8_wire_rt_set_req {
    uint32_t dev_h, rt_h, ds_h, flags;
} p_d3d8_wire_rt_set_req_t;

/* Group D (45..55): vs_1_1 & ps_1_1..1_4 shaders, constants, binding & AIR warm-up. */
typedef struct p_d3d8_wire_vs_create_req {
    uint64_t decl_ptr; /* qword 0: BS_WPB_PTR_MASK_IN(0u) */
    uint64_t func_ptr; /* qword 1: BS_WPB_PTR_MASK_IN(1u), 0 for FFP+vdecl */
    uint32_t dev_h, decl_dwords, func_dwords, usage;
} p_d3d8_wire_vs_create_req_t;

typedef struct p_d3d8_wire_ps_create_req {
    uint64_t func_ptr; /* qword 0: BS_WPB_PTR_MASK_IN(0u) */
    uint32_t dev_h, func_dwords, flags, reserved;
} p_d3d8_wire_ps_create_req_t;

typedef struct p_d3d8_wire_const_get_req {
    uint32_t dev_h, start_reg, vec4_count, reserved;
} p_d3d8_wire_const_get_req_t;

typedef struct p_d3d8_wire_shader_const {
    uint32_t dev_h, start_reg, vec4_count, reserved;
    float    data[384]; /* Up to 96 float4 registers (vs_1_1 c0..c95 / ps_1_x c0..c7) */
} p_d3d8_wire_shader_const_t;

typedef struct p_d3d8_wire_shader_warm_req {
    uint32_t dev_h, warm_kind, fvf, flags;
    uint32_t light_count, stage_count, alpha_func, fog_mode;
} p_d3d8_wire_shader_warm_req_t;

static_assert(sizeof(p_d3d8_wire_ping_req_t) == 8u, "ping_req must be 8 bytes");
static_assert(sizeof(p_d3d8_wire_ping_rep_t) == 32u, "ping_rep must be 32 bytes");
static_assert(sizeof(p_d3d8_wire_noop_req_t) == 8u, "noop_req must be 8 bytes");
static_assert(sizeof(p_d3d8_wire_status_rep_t) == 8u, "status_rep must be 8 bytes");
static_assert(sizeof(p_d3d8_wire_caps_req_t) == 16u, "caps_req must be 16 bytes");
static_assert(sizeof(p_d3d8_wire_caps_rep_t) == 184u, "caps_rep must be 184 bytes");
static_assert(sizeof(p_d3d8_wire_adapter_id_rep_t) == 248u, "adapter_id must be 248 bytes");
static_assert(sizeof(p_d3d8_wire_mode_rep_t) == 24u, "mode_rep must be 24 bytes");
static_assert(sizeof(p_d3d8_wire_check_req_t) == 32u, "check_req must be 32 bytes");
static_assert(sizeof(p_d3d8_wire_pp_t) == 64u, "pp must be 64 bytes");
static_assert(sizeof(p_d3d8_wire_dev_create_req_t) == 80u, "dev_create_req must be 80 bytes");
static_assert(sizeof(p_d3d8_wire_dev_rep_t) == 88u, "dev_rep must be 88 bytes");
static_assert(sizeof(p_d3d8_wire_dev_reset_req_t) == 72u, "dev_reset_req must be 72 bytes");
static_assert(sizeof(p_d3d8_wire_handle_req_t) == 8u, "handle_req must be 8 bytes");
static_assert(sizeof(p_d3d8_wire_present_req_t) == 56u, "present_req must be 56 bytes");
static_assert(sizeof(p_d3d8_wire_gamma_t) == 1552u, "gamma must be 1552 bytes");
static_assert(sizeof(p_d3d8_wire_res_rep_t) == 16u, "res_rep must be 16 bytes");
static_assert(sizeof(p_d3d8_wire_buf_create_req_t) == 32u, "buf_create_req must be 32 bytes");
static_assert(sizeof(p_d3d8_wire_buf_upload_req_t) == 32u, "buf_upload_req must be 32 bytes");
static_assert(sizeof(p_d3d8_wire_tex_create_req_t) == 48u, "tex_create_req must be 48 bytes");
static_assert(sizeof(p_d3d8_wire_tex_upload_req_t) == 56u, "tex_upload_req must be 56 bytes");
static_assert(sizeof(p_d3d8_wire_tex_copy_req_t) == 56u, "tex_copy_req must be 56 bytes");
static_assert(sizeof(p_d3d8_wire_palette_t) == 1040u, "palette must be 1040 bytes");
static_assert(sizeof(p_d3d8_wire_rt_set_req_t) == 16u, "rt_set_req must be 16 bytes");
static_assert(sizeof(p_d3d8_wire_vs_create_req_t) == 32u, "vs_create_req must be 32 bytes");
static_assert(sizeof(p_d3d8_wire_ps_create_req_t) == 24u, "ps_create_req must be 24 bytes");
static_assert(sizeof(p_d3d8_wire_const_get_req_t) == 16u, "const_get_req must be 16 bytes");
static_assert(sizeof(p_d3d8_wire_shader_const_t) == 1552u, "shader_const must be 1552 bytes");
static_assert(sizeof(p_d3d8_wire_shader_warm_req_t) == 32u, "shader_warm_req must be 32 bytes");

#ifdef __cplusplus
}
#endif

#include "p_d3d8_wire_draw.h"

#endif /* P_D3D8_WIRE_H */
