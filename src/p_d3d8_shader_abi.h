/*
 * d3d8.patron/src/p_d3d8_shader_abi.h
 * Dual Pure-C23 / Metal 3.2 Shared Uniform Layouts & Disjoint Metal 4 Binding Slot Map.
 *
 * ZERO Metal/ObjC types in C23 mode; 16-byte vector aligned across CPU and GPU.
 */
#ifndef P_D3D8_SHADER_ABI_H
#define P_D3D8_SHADER_ABI_H

/* Patron-private unified Metal 4 MTL4ArgumentTable slot map (zero VS/FS collisions) */
#define P_D3D8_SLOT_VS_STREAM0     0u  /* 0..7: vertex streams s0..s7 (or present uv_rect at 0) */
#define P_D3D8_SLOT_VS_UNIFORMS    16u /* FfpVertexUniforms */
#define P_D3D8_SLOT_VS_CONSTS      17u /* vs.1.x float4[96] constants */
#define P_D3D8_SLOT_VS_PROGRAM     18u /* vs.1.x uint4[] decoded bytecode */
#define P_D3D8_SLOT_VS_PALETTE     19u /* FfpBlendMatrix[256] */
#define P_D3D8_SLOT_VS_CLIP_STATUS 20u /* atomic_uint clip_status */
#define P_D3D8_SLOT_VS_CLIP_BITS   21u /* uint clip_plane_bits */
#define P_D3D8_SLOT_VS_LINE_DRAW   22u /* uint4 line_draw */
#define P_D3D8_SLOT_VS_LINE_IDX    23u /* uchar[] line_indices */
#define P_D3D8_SLOT_VS_CLIP_EXT    24u /* atomic_uint[4] clip_extents */

/* Disjoint FS buffer slots (25..28) so Metal 4 unified argument table never collides with VS */
#define P_D3D8_SLOT_FS_UNIFORMS    25u /* FfpFragmentUniforms */
#define P_D3D8_SLOT_FS_CONSTS      26u /* ps.1.x float4[8] constants */
#define P_D3D8_SLOT_FS_PROGRAM     27u /* ps.1.x uint4[] decoded bytecode */
#define P_D3D8_SLOT_FS_UTIL        28u /* gamma ramp / CursorPlace / PaletteExpand */
#define P_D3D8_SLOT_DRAW_ARGBUF    29u /* Tongs Tier-2 D3D8 Draw Argument Buffer (55 slots) */

/* Texture slots (0..31 within Apple Silicon 128-texture table) */
#define P_D3D8_SLOT_TEX_2D_BASE    0u  /* 0..7   t2d[8] */
#define P_D3D8_SLOT_TEX_CUBE_BASE  8u  /* 8..15  tcube[8] */
#define P_D3D8_SLOT_TEX_COVER_BASE 16u /* 16..23 tcover[8] */
#define P_D3D8_SLOT_TEX_3D_BASE    24u /* 24..31 t3d[8] */

/* Native Metal 4 sampler slots (0..7 within 16-sampler table) */
#define P_D3D8_SLOT_SMP_BASE       0u  /* 0..7   smp[8] */

/* FfpVertexUniforms::flags.x bits */
#define P_D3D8_VS_LIGHTING         (1u << 0)
#define P_D3D8_VS_NORMALIZE        (1u << 1)
#define P_D3D8_VS_LOCAL_VIEWER     (1u << 2)
#define P_D3D8_VS_SPECULAR         (1u << 3)
#define P_D3D8_VS_PRETRANSFORMED   (1u << 4)
#define P_D3D8_VS_RANGE_FOG        (1u << 5)
#define P_D3D8_VS_COLOR_VERTEX     (1u << 6)
#define P_D3D8_VS_POINT_SCALE      (1u << 7)
#define P_D3D8_VS_BLEND_ON         (1u << 8)
#define P_D3D8_VS_BLEND_INDEXED    (1u << 9)
#define P_D3D8_VS_TWEEN            (1u << 10)

/* FfpFragmentUniforms::flags.w bits */
#define P_D3D8_FS_FOG              (1u << 0)
#define P_D3D8_FS_TABLE_FOG        (1u << 1)
#define P_D3D8_FS_SPECULAR_ADD     (1u << 2)
#define P_D3D8_FS_FLAT_SHADING     (1u << 3)

/* Function constant indices (0..39) matching p_d3d8_ffp.metal */
#define P_D3D8_FC_TEXCOORDS        0u
#define P_D3D8_FC_FLAT             1u
#define P_D3D8_FC_LIGHTS           2u
#define P_D3D8_FC_ACTIVE_STAGES    3u
#define P_D3D8_FC_ALPHA_FUNC       4u
#define P_D3D8_FC_FS_FLAGS         5u
#define P_D3D8_FC_WRAP             6u
#define P_D3D8_FC_POINT_SPRITE     7u
#define P_D3D8_FC_COLOR_BASE       8u  /* 8..15  stage color op/args */
#define P_D3D8_FC_ALPHA_BASE       16u /* 16..23 stage alpha op/args */
#define P_D3D8_FC_EXTRA_BASE       24u /* 24..31 stage extra/kind/proj */
#define P_D3D8_FC_CLIP_PLANES      32u
#define P_D3D8_FC_BORDER           33u
#define P_D3D8_FC_W_DEPTH          35u
#define P_D3D8_FC_LINE_PATTERN     36u
#define P_D3D8_FC_LINE_EXTEND      37u
#define P_D3D8_FC_DITHER           38u
#define P_D3D8_FC_SHADER_BLEND     39u

/* Shader program limits (D3D8 vs.1.1 after macro expansion / ps.1.4) */
#define P_D3D8_VP_MAX_INSTR        1024u
#define P_D3D8_PP_MAX_INSTR        256u
#define P_D3D8_PP_MAX_VALUE        8.0f
#define P_D3D8_VTX_NUM_REGS        17u

#if defined(__METAL_VERSION__)

constant uint kVsLighting       = P_D3D8_VS_LIGHTING;
constant uint kVsNormalize      = P_D3D8_VS_NORMALIZE;
constant uint kVsLocalViewer    = P_D3D8_VS_LOCAL_VIEWER;
constant uint kVsSpecular       = P_D3D8_VS_SPECULAR;
constant uint kVsPretransformed = P_D3D8_VS_PRETRANSFORMED;
constant uint kVsRangeFog       = P_D3D8_VS_RANGE_FOG;
constant uint kVsColorVertex    = P_D3D8_VS_COLOR_VERTEX;
constant uint kVsPointScale     = P_D3D8_VS_POINT_SCALE;
constant uint kVsBlendOn        = P_D3D8_VS_BLEND_ON;
constant uint kVsBlendIndexed   = P_D3D8_VS_BLEND_INDEXED;
constant uint kVsTween          = P_D3D8_VS_TWEEN;

constant uint kFsFog            = P_D3D8_FS_FOG;
constant uint kFsTableFog       = P_D3D8_FS_TABLE_FOG;
constant uint kFsSpecularAdd    = P_D3D8_FS_SPECULAR_ADD;
constant uint kFsFlatShading    = P_D3D8_FS_FLAT_SHADING;

struct FfpBlendMatrix {
    float4x4 world_view;
    float4x4 normal_matrix;
};

struct FfpLightUniform {
    float4 diffuse;
    float4 specular;
    float4 ambient;
    float4 position;
    float4 direction;
    float4 attenuation;
    float4 spot;
};

struct FfpVertexUniforms {
    float4x4        world_view;
    float4x4        projection;
    float4x4        normal_matrix;
    float4x4        texture[8];
    float4          material_diffuse;
    float4          material_ambient;
    float4          material_specular;
    float4          material_emissive;
    float4          global_ambient;
    float4          misc;
    float4          point;
    float4          fog;
    float4          viewport;
    float4          depth_range;
    uint4           flags;
    uint4           texcoord[8];
    uint4           element[17];
    uint4           stride[4];
    FfpLightUniform lights[8];
    float4          clip_planes[6];
    float4          tween;
};

struct FfpStageUniform {
    uint4  ops;
    float4 bump;
    float4 bump_l;
};

struct FfpFragmentUniforms {
    FfpStageUniform stages[8];
    float4          texture_factor;
    float4          fog_color;
    float4          fog;
    uint4           flags;
    float4          w_depth;
    float4          depth_range;
    uint4           line_pattern;
};

#else /* Pure C23 */

#include <stdint.h>

typedef struct p_d3d8_f4 {
    alignas(16) float v[4];
} p_d3d8_f4_t;

typedef struct p_d3d8_u4 {
    alignas(16) uint32_t v[4];
} p_d3d8_u4_t;

typedef struct p_d3d8_m4 {
    alignas(16) float m[16]; /* row-major D3DMATRIX copied verbatim: M*v in MSL == v*M in D3D */
} p_d3d8_m4_t;

typedef struct p_d3d8_blend_mat {
    p_d3d8_m4_t world_view;
    p_d3d8_m4_t normal_matrix;
} p_d3d8_blend_mat_t;

typedef struct p_d3d8_light_u {
    p_d3d8_f4_t diffuse;
    p_d3d8_f4_t specular;
    p_d3d8_f4_t ambient;
    p_d3d8_f4_t position;
    p_d3d8_f4_t direction;
    p_d3d8_f4_t attenuation;
    p_d3d8_f4_t spot;
} p_d3d8_light_u_t;

typedef struct p_d3d8_ffp_vs_u {
    p_d3d8_m4_t      world_view;
    p_d3d8_m4_t      projection;
    p_d3d8_m4_t      normal_matrix;
    p_d3d8_m4_t      texture[8];
    p_d3d8_f4_t      material_diffuse;
    p_d3d8_f4_t      material_ambient;
    p_d3d8_f4_t      material_specular;
    p_d3d8_f4_t      material_emissive;
    p_d3d8_f4_t      global_ambient;
    p_d3d8_f4_t      misc;
    p_d3d8_f4_t      point;
    p_d3d8_f4_t      fog;
    p_d3d8_f4_t      viewport;
    p_d3d8_f4_t      depth_range;
    p_d3d8_u4_t      flags;
    p_d3d8_u4_t      texcoord[8];
    p_d3d8_u4_t      element[17];
    p_d3d8_u4_t      stride[4];
    p_d3d8_light_u_t lights[8];
    p_d3d8_f4_t      clip_planes[6];
    p_d3d8_f4_t      tween;
} p_d3d8_ffp_vs_u_t;

typedef struct p_d3d8_stage_u {
    p_d3d8_u4_t ops;
    p_d3d8_f4_t bump;
    p_d3d8_f4_t bump_l;
} p_d3d8_stage_u_t;

typedef struct p_d3d8_ffp_fs_u {
    p_d3d8_stage_u_t stages[8];
    p_d3d8_f4_t      texture_factor;
    p_d3d8_f4_t      fog_color;
    p_d3d8_f4_t      fog;
    p_d3d8_u4_t      flags;
    p_d3d8_f4_t      w_depth;
    p_d3d8_f4_t      depth_range;
    p_d3d8_u4_t      line_pattern;
} p_d3d8_ffp_fs_u_t;

typedef struct p_d3d8_cursor_place {
    alignas(16) float origin[2];
    float             scale[2];
} p_d3d8_cursor_place_t;

typedef struct p_d3d8_palette_expand_u {
    alignas(16) uint32_t level;
    uint32_t             alpha_mode; /* 0 opaque, 1 entries, 2 texel */
    uint32_t             pad[2];
    uint32_t             entries[256];
} p_d3d8_palette_expand_u_t;

static_assert(sizeof(p_d3d8_blend_mat_t) == 128u, "FfpBlendMatrix size mismatch");
static_assert(sizeof(p_d3d8_light_u_t) == 112u, "FfpLightUniform size mismatch");
static_assert(sizeof(p_d3d8_ffp_vs_u_t) == 2352u, "FfpVertexUniforms size mismatch");
static_assert(sizeof(p_d3d8_ffp_fs_u_t) == 496u, "FfpFragmentUniforms size mismatch");
static_assert(sizeof(p_d3d8_palette_expand_u_t) == 1040u, "PaletteExpand size mismatch");

typedef struct p_d3d8_vtx_elem {
    uint8_t  present;
    uint8_t  stream;
    uint8_t  fmt; /* 0=FLOAT1..3=FLOAT4, 4=D3DCOLOR, 5=UBYTE4, 6=SHORT2, 7=SHORT4 */
    uint8_t  _pad;
    uint16_t offset;
    uint16_t _pad2;
} p_d3d8_vtx_elem_t;

typedef struct p_d3d8_vtx_layout {
    p_d3d8_vtx_elem_t reg[P_D3D8_VTX_NUM_REGS];
    uint32_t          implied_stride[8];
    uint16_t          stream_mask;
    uint8_t           valid;
    uint8_t           pretransformed;
} p_d3d8_vtx_layout_t;

typedef struct p_d3d8_decl_const {
    uint32_t reg;
    float    value[4];
} p_d3d8_decl_const_t;

typedef struct p_d3d8_tess_outs {
    int32_t normal_in;
    int32_t normal_out;
    int32_t uv_reg;
} p_d3d8_tess_outs_t;

/* Embedded offline-compiled AOT Metal 4 AIR (.metallib) accessors */
const uint8_t *p_d3d8_ffp_air_bytes(void);
uint32_t       p_d3d8_ffp_air_len(void);

#endif /* __METAL_VERSION__ */
#endif /* P_D3D8_SHADER_ABI_H */
