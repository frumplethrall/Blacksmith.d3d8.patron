/*
 * d3d8.patron/include/p_d3d8_types.h
 * Pure-C23 Direct3D 8 domain constants, enums, and fixed-width PODs.
 *
 * ZERO Win32 (<windows.h>/<d3d8.h>), Metal, Objective-C, C++, or static inline functions.
 * Numeric values match the official DirectX 8.1 SDK ABI so guest PE shims pass them verbatim.
 */
#ifndef P_D3D8_TYPES_H
#define P_D3D8_TYPES_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Status codes (Patron-internal + D3D8 mapping friendly) */
#define P_D3D8_OK              0
#define P_D3D8_ERR_INVALID    -1
#define P_D3D8_ERR_NOMEM      -2
#define P_D3D8_ERR_NOTAVAIL   -3
#define P_D3D8_ERR_UNSUPP     -4
#define P_D3D8_ERR_DEVLOST    -5
#define P_D3D8_ERR_GPU        -6

/* D3D8 Surface / Resource Formats (exact D3DFORMAT values) */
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
#define P_D3D8_FMT_DXT1         0x31545844u /* 'DXT1' */
#define P_D3D8_FMT_DXT2         0x32545844u /* 'DXT2' */
#define P_D3D8_FMT_DXT3         0x33545844u /* 'DXT3' */
#define P_D3D8_FMT_DXT4         0x34545844u /* 'DXT4' */
#define P_D3D8_FMT_DXT5         0x35545844u /* 'DXT5' */
#define P_D3D8_FMT_UYVY         0x59565955u /* 'UYVY' */
#define P_D3D8_FMT_YUY2         0x32595559u /* 'YUY2' */

/* D3D8 Resource types (D3DRESOURCETYPE) */
#define P_D3D8_RTYPE_SURFACE       1u
#define P_D3D8_RTYPE_VOLUME        2u
#define P_D3D8_RTYPE_TEXTURE       3u
#define P_D3D8_RTYPE_VOLUMETEXTURE 4u
#define P_D3D8_RTYPE_CUBETEXTURE   5u
#define P_D3D8_RTYPE_VERTEXBUFFER  6u
#define P_D3D8_RTYPE_INDEXBUFFER   7u

/* D3D8 Pools (D3DPOOL) */
#define P_D3D8_POOL_DEFAULT   0u
#define P_D3D8_POOL_MANAGED   1u
#define P_D3D8_POOL_SYSTEMMEM 2u
#define P_D3D8_POOL_SCRATCH   3u

/* D3D8 Usage bits (D3DUSAGE_*) */
#define P_D3D8_USAGE_RENDERTARGET 0x00000001u
#define P_D3D8_USAGE_DEPTHSTENCIL 0x00000002u
#define P_D3D8_USAGE_WRITEONLY    0x00000008u
#define P_D3D8_USAGE_SOFTWAREPROC 0x00000010u
#define P_D3D8_USAGE_DONOTCLIP    0x00000020u
#define P_D3D8_USAGE_POINTS       0x00000040u
#define P_D3D8_USAGE_RTPATCHES    0x00000080u
#define P_D3D8_USAGE_NPATCHES     0x00000100u
#define P_D3D8_USAGE_DYNAMIC      0x00000200u

/* D3D8 Lock flags (D3DLOCK_*) */
#define P_D3D8_LOCK_READONLY      0x00000010u
#define P_D3D8_LOCK_NOSYSLOCK     0x00000800u
#define P_D3D8_LOCK_NOOVERWRITE   0x00001000u
#define P_D3D8_LOCK_DISCARD       0x00002000u
#define P_D3D8_LOCK_NO_DIRTY_UPD  0x00008000u

/* D3D8 Device / SwapEffect / Presentation intervals */
#define P_D3D8_DEVTYPE_HAL        1u
#define P_D3D8_SWAPEFFECT_DISCARD 1u
#define P_D3D8_SWAPEFFECT_FLIP    2u
#define P_D3D8_SWAPEFFECT_COPY    3u
#define P_D3D8_SWAPEFFECT_COPY_VSYNC 4u
#define P_D3D8_PRESENT_INTERVAL_DEFAULT   0x00000000u
#define P_D3D8_PRESENT_INTERVAL_ONE       0x00000001u
#define P_D3D8_PRESENT_INTERVAL_IMMEDIATE 0x80000000u

/* D3D8 Domain architectural ceilings */
#define P_D3D8_MAX_STAGES        8u
#define P_D3D8_MAX_STREAMS       8u
#define P_D3D8_MAX_LIGHTS        8u
#define P_D3D8_MAX_CLIP_PLANES   6u
#define P_D3D8_MAX_WORLD_MATS    256u
#define P_D3D8_MAX_VS_CONSTS     96u
#define P_D3D8_MAX_PS_CONSTS     8u
#define P_D3D8_PALETTE_ENTRIES   256u
#define P_D3D8_MAX_PALETTES      65536u

typedef struct p_d3d8_display_mode {
    uint32_t width;
    uint32_t height;
    uint32_t refresh_rate;
    uint32_t format; /* P_D3D8_FMT_* */
} p_d3d8_display_mode_t;

typedef struct p_d3d8_adapter_id {
    char     driver[64];
    char     description[128];
    uint32_t driver_ver_high;
    uint32_t driver_ver_low;
    uint32_t vendor_id;
    uint32_t device_id;
    uint32_t subsys_id;
    uint32_t revision;
    uint8_t  guid[16];
    uint32_t whql_level;
    uint32_t _pad_whql;
    uint64_t video_mem_bytes;
} p_d3d8_adapter_id_t;

_Static_assert(sizeof(p_d3d8_display_mode_t) == 16u, "p_d3d8_display_mode_t ABI size");
_Static_assert(sizeof(p_d3d8_adapter_id_t) == 248u, "p_d3d8_adapter_id_t ABI size");

/* Mirrors D3DCAPS8 fields in architecture-neutral fixed-width layout. */
typedef struct p_d3d8_caps {
    uint32_t device_type;
    uint32_t adapter_ordinal;
    uint32_t caps;
    uint32_t caps2;
    uint32_t caps3;
    uint32_t presentation_intervals;
    uint32_t cursor_caps;
    uint32_t dev_caps;
    uint32_t primitive_misc_caps;
    uint32_t raster_caps;
    uint32_t z_cmp_caps;
    uint32_t src_blend_caps;
    uint32_t dest_blend_caps;
    uint32_t alpha_cmp_caps;
    uint32_t shade_caps;
    uint32_t texture_caps;
    uint32_t texture_filter_caps;
    uint32_t cube_texture_filter_caps;
    uint32_t volume_texture_filter_caps;
    uint32_t texture_address_caps;
    uint32_t volume_texture_address_caps;
    uint32_t line_caps;
    uint32_t max_texture_width;
    uint32_t max_texture_height;
    uint32_t max_volume_extent;
    uint32_t max_texture_repeat;
    uint32_t max_texture_aspect_ratio;
    uint32_t max_anisotropy;
    float    max_vertex_w;
    float    guard_band_left;
    float    guard_band_top;
    float    guard_band_right;
    float    guard_band_bottom;
    float    extents_adjust;
    uint32_t stencil_caps;
    uint32_t fvf_caps;
    uint32_t texture_op_caps;
    uint32_t max_texture_blend_stages;
    uint32_t max_simultaneous_textures;
    uint32_t vertex_processing_caps;
    uint32_t max_active_lights;
    uint32_t max_user_clip_planes;
    uint32_t max_vertex_blend_matrices;
    uint32_t max_vertex_blend_matrix_index;
    float    max_point_size;
    uint32_t max_primitive_count;
    uint32_t max_vertex_index;
    uint32_t max_streams;
    uint32_t max_stream_stride;
    uint32_t vertex_shader_version;
    uint32_t max_vertex_shader_const;
    uint32_t pixel_shader_version;
    float    max_pixel_shader_value;
    uint32_t supported_sample_mask; /* bit N set -> N-sample MSAA supported */
    uint32_t alpha0_border_errata;  /* 1 if Temper reports BS_TEMPER_FEAT_ALPHA0_BORDER_ERRATA */
} p_d3d8_caps_t;

typedef struct p_d3d8_present_params {
    uint32_t backbuffer_width;
    uint32_t backbuffer_height;
    uint32_t backbuffer_format;
    uint32_t backbuffer_count;
    uint32_t multisample_type;
    uint32_t swap_effect;
    uint32_t windowed;
    uint32_t enable_auto_ds;
    uint32_t auto_ds_format;
    uint32_t flags;
    uint32_t fullscreen_refresh_hz;
    uint32_t presentation_interval;
    uint32_t behavior_flags;
} p_d3d8_present_params_t;

typedef struct p_d3d8_pal_entry {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    uint8_t flags; /* alpha when ALPHAPALETTE active */
} p_d3d8_pal_entry_t;

typedef struct p_d3d8_buf_desc {
    uint32_t byte_size;
    uint32_t usage;  /* P_D3D8_USAGE_* */
    uint32_t fvf;    /* vertex buffer FVF (0 for index buffer) */
    uint32_t format; /* P_D3D8_FMT_VERTEXDATA / INDEX16 / INDEX32 */
    uint32_t pool;   /* P_D3D8_POOL_* */
    uint32_t is_index;
} p_d3d8_buf_desc_t;

typedef struct p_d3d8_tex_desc {
    uint32_t rtype;        /* P_D3D8_RTYPE_{SURFACE,TEXTURE,CUBETEXTURE,VOLUMETEXTURE} */
    uint32_t width;
    uint32_t height;
    uint32_t depth;        /* 1 for 2D/Cube, >= 1 for Volume */
    uint32_t mip_levels;   /* 0 = full mip chain */
    uint32_t format;       /* P_D3D8_FMT_* */
    uint32_t usage;        /* P_D3D8_USAGE_* */
    uint32_t pool;         /* P_D3D8_POOL_* */
    uint32_t sample_count; /* 0 or 1 = single-sample; 2/4 = MSAA */
} p_d3d8_tex_desc_t;

typedef struct p_d3d8_box {
    uint32_t left;
    uint32_t top;
    uint32_t right;
    uint32_t bottom;
    uint32_t front;
    uint32_t back;
} p_d3d8_box_t;

typedef struct p_d3d8_pipe_stats {
    uint32_t ffp_lib_ready;
    uint32_t clear_lib_ready;
    uint32_t fan_cpso_ready;
    uint32_t pso_cached;
    uint32_t ds_cached;
    uint32_t smp_cached;
    uint32_t vs_live;
    uint32_t ps_live;
    uint32_t tongs_argbuf_slots;
    uint32_t tongs_argbuf_bytes;
    uint64_t tongs_ring_allocs;
    uint64_t tongs_pass_cache_hits;
    uint64_t tongs_pass_cache_misses;
} p_d3d8_pipe_stats_t;

typedef struct p_d3d8_pipe_warmup {
    uint32_t kind;             /* 0=FFP, 1=VS_PROG+FFP, 2=FFP+PS_PROG, 3=VS+PS, 4=PRESENT, 8=BLIT, 9=CLEAR */
    uint32_t color_fmt;        /* P_D3D8_FMT_* */
    uint32_t depth_fmt;        /* P_D3D8_FMT_* or 0 */
    uint32_t sample_count;     /* 1, 2, 4 */
    uint32_t blend_enable;     /* 0 or 1 */
    uint32_t src_blend;        /* D3DBLEND 1..13 */
    uint32_t dst_blend;        /* D3DBLEND 1..13 */
    uint32_t blend_op;         /* D3DBLENDOP 1..5 */
    uint32_t color_write_mask; /* D3DCOLORWRITEENABLE bits 0..15 */
    uint32_t active_stages;    /* 0..8 */
    uint32_t alpha_func;       /* 0=off, 1..8=D3DCMP_* */
    uint32_t z_enable;         /* 0 or 1 */
    uint32_t z_write;          /* 0 or 1 */
    uint32_t z_func;           /* D3DCMP 1..8 */
    uint32_t min_filter;       /* D3DTEXF 1..3 */
    uint32_t mag_filter;       /* D3DTEXF 1..3 */
    uint32_t mip_filter;       /* D3DTEXF 0..2 */
    uint32_t addr_u;           /* D3DTADDRESS 1..5 */
    uint32_t addr_v;           /* D3DTADDRESS 1..5 */
    uint32_t max_aniso;        /* 1..16 */
} p_d3d8_pipe_warmup_t;

/* D3D8 Primitive types (D3DPRIMITIVETYPE) */
#define P_D3D8_PT_POINTLIST      1u
#define P_D3D8_PT_LINELIST       2u
#define P_D3D8_PT_LINESTRIP      3u
#define P_D3D8_PT_TRIANGLELIST   4u
#define P_D3D8_PT_TRIANGLESTRIP  5u
#define P_D3D8_PT_TRIANGLEFAN    6u

/* D3D8 Clear flags (D3DCLEAR_*) */
#define P_D3D8_CLEAR_TARGET      0x00000001u
#define P_D3D8_CLEAR_ZBUFFER     0x00000002u
#define P_D3D8_CLEAR_STENCIL     0x00000004u

/* D3D8 State block types (D3DSTATEBLOCKTYPE) */
#define P_D3D8_SBT_ALL           1u
#define P_D3D8_SBT_PIXELSTATE    2u
#define P_D3D8_SBT_VERTEXSTATE   3u

/* D3D8 Transform types (D3DTRANSFORMSTATETYPE) */
#define P_D3D8_TS_VIEW           2u
#define P_D3D8_TS_PROJECTION     3u
#define P_D3D8_TS_TEXTURE0       16u /* 16..23 */
#define P_D3D8_TS_WORLD0         256u /* 256..511 */

/* D3D8 State table ceilings */
#define P_D3D8_RS_MAX            256u
#define P_D3D8_TSS_MAX           32u

typedef struct p_d3d8_viewport {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
    float    min_z;
    float    max_z;
} p_d3d8_viewport_t;

typedef struct p_d3d8_rect {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} p_d3d8_rect_t;

typedef struct p_d3d8_matrix {
    float m[16];
} p_d3d8_matrix_t;

typedef struct p_d3d8_material {
    float diffuse[4];
    float ambient[4];
    float specular[4];
    float emissive[4];
    float power;
} p_d3d8_material_t;

typedef struct p_d3d8_light {
    uint32_t type; /* 1=POINT, 2=SPOT, 3=DIRECTIONAL */
    float    diffuse[4];
    float    specular[4];
    float    ambient[4];
    float    position[3];
    float    direction[3];
    float    range;
    float    falloff;
    float    attenuation[3];
    float    theta;
    float    phi;
} p_d3d8_light_t;

typedef struct p_d3d8_gamma_ramp {
    uint16_t red[256];
    uint16_t green[256];
    uint16_t blue[256];
} p_d3d8_gamma_ramp_t;

typedef struct p_d3d8_clip_status {
    uint32_t clip_union;
    uint32_t clip_intersection;
} p_d3d8_clip_status_t;

typedef struct p_d3d8_rectpatch_info {
    uint32_t start_vertex_offset_width;
    uint32_t start_vertex_offset_height;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t basis;  /* 0=BEZIER, 1=BSPLINE, 2=INTERPOLATE */
    uint32_t order;  /* 1=LINEAR, 3=CUBIC, 5=QUINTIC */
} p_d3d8_rectpatch_info_t;

typedef struct p_d3d8_tripatch_info {
    uint32_t start_vertex_offset;
    uint32_t num_vertices;
    uint32_t basis;
    uint32_t order;
} p_d3d8_tripatch_info_t;

_Static_assert(sizeof(p_d3d8_caps_t) == 220u, "p_d3d8_caps_t ABI size");
_Static_assert(sizeof(p_d3d8_present_params_t) == 52u, "p_d3d8_present_params_t ABI size");
_Static_assert(sizeof(p_d3d8_buf_desc_t) == 24u, "p_d3d8_buf_desc_t ABI size");
_Static_assert(sizeof(p_d3d8_tex_desc_t) == 36u, "p_d3d8_tex_desc_t ABI size");
_Static_assert(sizeof(p_d3d8_box_t) == 24u, "p_d3d8_box_t ABI size");
_Static_assert(sizeof(p_d3d8_viewport_t) == 24u, "p_d3d8_viewport_t ABI size");
_Static_assert(sizeof(p_d3d8_rect_t) == 16u, "p_d3d8_rect_t ABI size");
_Static_assert(sizeof(p_d3d8_matrix_t) == 64u, "p_d3d8_matrix_t ABI size");
_Static_assert(sizeof(p_d3d8_material_t) == 68u, "p_d3d8_material_t ABI size");
_Static_assert(sizeof(p_d3d8_light_t) == 104u, "p_d3d8_light_t ABI size");
_Static_assert(sizeof(p_d3d8_gamma_ramp_t) == 1536u, "p_d3d8_gamma_ramp_t ABI size");
_Static_assert(sizeof(p_d3d8_rectpatch_info_t) == 28u, "p_d3d8_rectpatch_info_t ABI size");
_Static_assert(sizeof(p_d3d8_tripatch_info_t) == 16u, "p_d3d8_tripatch_info_t ABI size");

#ifdef __cplusplus
}
#endif

#endif /* P_D3D8_TYPES_H */
