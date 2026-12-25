/*
 * d3d8.patron/src/p_d3d8_shader_abi.hpp
 * Single-source Tongs Tier-2 ArgBuf slot map (buffer 29, 45 slots) and 16B-aligned
 * GPU uniform / FFP key / vertex-declaration ABI shared by kit_d3d8 and Kind 6.
 */
#ifndef P_D3D8_SHADER_ABI_HPP
#define P_D3D8_SHADER_ABI_HPP

#include <cstddef>
#include <cstdint>

namespace d3d8 {

inline constexpr uint32_t kDrawArgBufSlot  = 29u;
inline constexpr uint32_t kAbTex2dBase     = 0u;  /* 0..7   Texture2D[8] */
inline constexpr uint32_t kAbTexCubeBase   = 8u;  /* 8..15  TextureCube[8] */
inline constexpr uint32_t kAbTex3dBase     = 16u; /* 16..23 Texture3D[8] */
inline constexpr uint32_t kAbSamplerBase   = 24u; /* 24..31 Sampler[8] */
inline constexpr uint32_t kAbVtxStreamBase = 32u; /* 32..39 Vertex streams s0..s7 */
inline constexpr uint32_t kAbVsUniforms    = 40u; /* FfpVsUniforms */
inline constexpr uint32_t kAbVsConsts      = 41u; /* float4[96] vs_1_1 constants */
inline constexpr uint32_t kAbVsPalette     = 42u; /* mat4[256] indexed skinning */
inline constexpr uint32_t kAbFsUniforms    = 43u; /* FfpFsUniforms */
inline constexpr uint32_t kAbFsConsts      = 44u; /* float4[8] ps_1_x constants */
inline constexpr uint32_t kAbTotalSlots    = 45u;
inline constexpr uint32_t kMaxVtxAttrs     = 17u;
inline constexpr uint32_t kMaxVsConsts     = 96u;
inline constexpr uint32_t kMaxPsConsts     = 8u;
inline constexpr uint32_t kMaxLights       = 8u;
inline constexpr uint32_t kMaxStages       = 8u;
inline constexpr uint8_t  kFfpFlagPointList    = 1u << 0;
inline constexpr uint8_t  kFfpFlagStandaloneVs = 1u << 1;
enum UtilShaderKind : uint32_t {
    kUtilPresent      = 0u,
    kUtilPresentGamma = 1u,
    kUtilCursor       = 2u,
    kUtilPalette      = 3u,
    kUtilBlit         = 4u,
    kUtilCount        = 5u,
};

struct alignas(16) FfpLight {
    float diffuse[4], specular[4], ambient[4];
    float pos_type[4], dir_range[4], atten_falloff[4], spot_angles[4], pad[4];
};
static_assert(sizeof(FfpLight) == 128u, "FfpLight must be 128 bytes");

struct alignas(16) FfpVsUniforms {
    float    wvp[16], wv[16], proj[16], norm_mat[16];
    float    viewport[4];
    float    mat_diffuse[4], mat_ambient[4], mat_specular[4], mat_emissive[4];
    float    global_ambient[4], fog_params[4], point_params[4], point_scale[4];
    float    clip_planes[6][4];
    float    tex_mat[kMaxStages][16];
    uint32_t stream_strides[kMaxStages];
    uint32_t color_src[4];
    FfpLight lights[kMaxLights];
};
static_assert(sizeof(FfpVsUniforms) == 2080u, "FfpVsUniforms must be 2080 bytes");

struct alignas(16) FfpFsUniforms {
    float tfactor[4], fog_color[4], fog_alpha[4];
    float bump_mat[kMaxStages][4], bump_lum[kMaxStages][4];
};
static_assert(sizeof(FfpFsUniforms) == 304u, "FfpFsUniforms must be 304 bytes");

struct VtxAttr {
    uint8_t  reg, stream, type, present;
    uint16_t offset, pad;
};

struct VtxConstDef {
    uint32_t reg;
    float    val[4];
};

struct VtxDeclLayout {
    uint32_t    attr_count, fvf, blend_weights, const_count;
    bool        is_rhw, indexed_blend;
    VtxAttr     attrs[kMaxVtxAttrs];
    VtxConstDef consts[16];
};

struct FfpStageKey {
    uint8_t color_op, color_arg1, color_arg2, color_arg0;
    uint8_t alpha_op, alpha_arg1, alpha_arg2, alpha_arg0;
    uint8_t tex_kind, tex_coord_idx, texgen_mode, tex_xform_flags;
    uint8_t result_to_temp, pad[3];
};

struct FfpKey {
    uint32_t    fvf, light_mask, clip_mask;
    uint8_t     lighting, normalize_n, local_viewer, specular_en;
    uint8_t     color_vertex, fog_en, vtx_fog_mode, tbl_fog_mode;
    uint8_t     range_fog, alpha_test_en, alpha_func, point_sprite;
    uint8_t     point_scale, flat_shade, stage_count, ffp_flags;
    FfpStageKey stages[kMaxStages];
};

} // namespace d3d8
#endif /* P_D3D8_SHADER_ABI_HPP */
