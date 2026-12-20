/*
 * d3d8.patron/src/p_d3d8_caps.c
 * Pure-C23 Direct3D 8 Format Table (37 formats), 10 Bidirectional Row Codecs,
 * P8/A8P8 Palette Expanders, and Temper-Driven Adapter/Caps/Display Queries.
 *
 * ZERO hardcoded Apple Silicon ceilings (derived dynamically from "forge.temper.v1"),
 * ZERO raw libc heap/mem/OS primitives, ZERO mutable globals, ZERO C++.
 */
#include "p_d3d8_internal.h"

#include "bs_bellows_hash.h"

#include <stddef.h>
#include <stdint.h>

/* ============================================================================
 * Canonical ABI pixel-format fact table (single source: bs_abi_formats.h)
 * ============================================================================ */
static constexpr bs_pixel_fmt_info_t kBsFmtInfo[BS_PIXEL_FMT_COUNT] = {
#define X(name, bb, bw, bh, dt, fl) [name] = { bb, bw, bh, dt, fl },
    BS_PIXEL_FORMAT_LIST(X)
#undef X
};

/* ============================================================================
 * Apple MTLPixelFormat numeric constants (verified against Metal SDK 27.2)
 * ============================================================================ */
#define MTL_FMT_R8_UNORM       10u
#define MTL_FMT_R8_UINT        13u
#define MTL_FMT_RG8_UNORM      30u
#define MTL_FMT_RG8_SNORM      32u
#define MTL_FMT_RG8_UINT       33u
#define MTL_FMT_B5G6R5_UNORM   40u
#define MTL_FMT_BGR5A1_UNORM   43u
#define MTL_FMT_RG16_UNORM     60u
#define MTL_FMT_RG16_SNORM     62u
#define MTL_FMT_RGBA8_SNORM    72u
#define MTL_FMT_RGB10A2_UNORM  90u
#define MTL_FMT_RGBA16_SNORM   112u
#define MTL_FMT_BC1_RGBA       130u
#define MTL_FMT_BC2_RGBA       132u
#define MTL_FMT_BC3_RGBA       134u
#define MTL_FMT_DEPTH16_UNORM  250u
#define MTL_FMT_DEPTH32_STENC8 260u

/* Swizzle shorthands built from canonical bs_swizzle_t (bs_abi_formats.h) */
#define SWZ_RGB1 P_D3D8_SWZ_PACK(BS_SWIZZLE_RED, BS_SWIZZLE_GREEN, BS_SWIZZLE_BLUE, BS_SWIZZLE_ONE)
#define SWZ_000R P_D3D8_SWZ_PACK(BS_SWIZZLE_ZERO, BS_SWIZZLE_ZERO, BS_SWIZZLE_ZERO, BS_SWIZZLE_RED)
#define SWZ_RRR1 P_D3D8_SWZ_PACK(BS_SWIZZLE_RED, BS_SWIZZLE_RED, BS_SWIZZLE_RED, BS_SWIZZLE_ONE)
#define SWZ_RRRG P_D3D8_SWZ_PACK(BS_SWIZZLE_RED, BS_SWIZZLE_RED, BS_SWIZZLE_RED, BS_SWIZZLE_GREEN)
#define SWZ_RG11 P_D3D8_SWZ_PACK(BS_SWIZZLE_RED, BS_SWIZZLE_GREEN, BS_SWIZZLE_ONE, BS_SWIZZLE_ONE)

/* Flag shorthands */
#define F_TEX   P_D3D8_FMT_FLAG_TEXTURE
#define F_RT    P_D3D8_FMT_FLAG_RT
#define F_DS    P_D3D8_FMT_FLAG_DS
#define F_PAL   P_D3D8_FMT_FLAG_PALETTE
#define F_ALP   P_D3D8_FMT_FLAG_ALPHA
#define F_STN   P_D3D8_FMT_FLAG_STENCIL
#define F_BC    P_D3D8_FMT_FLAG_BC

/* Single canonical immutable table of all 37 Direct3D 8.1 formats.
 * Metal block dimensions and bytes-per-pixel/block come from Anvil + bs_abi_formats.h. */
static const p_d3d8_fmt_info_t kD3d8Formats[37] = {
    { P_D3D8_FMT_A8R8G8B8,     BS_CORE_FMT_BGRA8_UNORM, P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_BGRA8_UNORM,        P_D3D8_CONV_NONE,             4u, 1u, (uint8_t)(F_TEX | F_RT | F_ALP), 0u },
    { P_D3D8_FMT_X8R8G8B8,     BS_CORE_FMT_BGRA8_UNORM, SWZ_RGB1,         BS_PIXEL_FMT_BGRA8_UNORM,        P_D3D8_CONV_NONE,             4u, 1u, (uint8_t)(F_TEX | F_RT),         0u },
    { P_D3D8_FMT_R5G6B5,       MTL_FMT_B5G6R5_UNORM,    P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_B5G6R5_UNORM,       P_D3D8_CONV_NONE,             2u, 1u, (uint8_t)(F_TEX | F_RT),         0u },
    { P_D3D8_FMT_A1R5G5B5,     MTL_FMT_BGR5A1_UNORM,    P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_BGR5A1_UNORM,       P_D3D8_CONV_NONE,             2u, 1u, (uint8_t)(F_TEX | F_RT | F_ALP), 0u },
    { P_D3D8_FMT_X1R5G5B5,     MTL_FMT_BGR5A1_UNORM,    SWZ_RGB1,         BS_PIXEL_FMT_BGR5A1_UNORM,       P_D3D8_CONV_NONE,             2u, 1u, (uint8_t)(F_TEX | F_RT),         0u },
    { P_D3D8_FMT_A4R4G4B4,     BS_CORE_FMT_BGRA8_UNORM, P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_BGRA8_UNORM,        P_D3D8_CONV_A4R4G4B4_BGRA8,   2u, 1u, (uint8_t)(F_TEX | F_ALP),        0u },
    { P_D3D8_FMT_X4R4G4B4,     BS_CORE_FMT_BGRA8_UNORM, SWZ_RGB1,         BS_PIXEL_FMT_BGRA8_UNORM,        P_D3D8_CONV_X4R4G4B4_BGRA8,   2u, 1u, (uint8_t)(F_TEX),                0u },
    { P_D3D8_FMT_A8,           MTL_FMT_R8_UNORM,        SWZ_000R,         BS_PIXEL_FMT_R8_UNORM,           P_D3D8_CONV_NONE,             1u, 1u, (uint8_t)(F_TEX | F_ALP),        0u },
    { P_D3D8_FMT_L8,           MTL_FMT_R8_UNORM,        SWZ_RRR1,         BS_PIXEL_FMT_R8_UNORM,           P_D3D8_CONV_NONE,             1u, 1u, (uint8_t)(F_TEX),                0u },
    { P_D3D8_FMT_A8L8,         MTL_FMT_RG8_UNORM,       SWZ_RRRG,         BS_PIXEL_FMT_RG8_UNORM,          P_D3D8_CONV_NONE,             2u, 1u, (uint8_t)(F_TEX | F_ALP),        0u },
    { P_D3D8_FMT_P8,           MTL_FMT_R8_UINT,         P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_R8_UINT,            P_D3D8_CONV_NONE,             1u, 1u, (uint8_t)(F_TEX | F_PAL | F_ALP), 0u },
    { P_D3D8_FMT_A8P8,         MTL_FMT_RG8_UINT,        P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_RG8_UINT,           P_D3D8_CONV_NONE,             2u, 1u, (uint8_t)(F_TEX | F_PAL | F_ALP), 0u },
    { P_D3D8_FMT_V8U8,         MTL_FMT_RG8_SNORM,       SWZ_RG11,         BS_PIXEL_FMT_RG8_SNORM,          P_D3D8_CONV_NONE,             2u, 1u, (uint8_t)(F_TEX),                0u },
    { P_D3D8_FMT_Q8W8V8U8,     MTL_FMT_RGBA8_SNORM,     P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_RGBA8_SNORM,        P_D3D8_CONV_NONE,             4u, 1u, (uint8_t)(F_TEX | F_ALP),        0u },
    { P_D3D8_FMT_V16U16,       MTL_FMT_RG16_SNORM,      SWZ_RG11,         BS_PIXEL_FMT_RG16_SNORM,         P_D3D8_CONV_NONE,             4u, 1u, (uint8_t)(F_TEX),                0u },
    { P_D3D8_FMT_X8L8V8U8,     MTL_FMT_RGBA16_SNORM,    SWZ_RGB1,         BS_PIXEL_FMT_RGBA16_SNORM,       P_D3D8_CONV_X8L8V8U8_RGBA16S, 4u, 1u, (uint8_t)(F_TEX),                0u },
    { P_D3D8_FMT_R8G8B8,       BS_CORE_FMT_BGRA8_UNORM, SWZ_RGB1,         BS_PIXEL_FMT_BGRA8_UNORM,        P_D3D8_CONV_R8G8B8_BGRA8,     3u, 1u, (uint8_t)(F_TEX),                0u },
    { P_D3D8_FMT_R3G3B2,       BS_CORE_FMT_BGRA8_UNORM, SWZ_RGB1,         BS_PIXEL_FMT_BGRA8_UNORM,        P_D3D8_CONV_R3G3B2_BGRA8,     1u, 1u, (uint8_t)(F_TEX),                0u },
    { P_D3D8_FMT_A8R3G3B2,     BS_CORE_FMT_BGRA8_UNORM, P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_BGRA8_UNORM,        P_D3D8_CONV_A8R3G3B2_BGRA8,   2u, 1u, (uint8_t)(F_TEX | F_ALP),        0u },
    { P_D3D8_FMT_A4L4,         MTL_FMT_RG8_UNORM,       SWZ_RRRG,         BS_PIXEL_FMT_RG8_UNORM,          P_D3D8_CONV_A4L4_RG8,         1u, 1u, (uint8_t)(F_TEX | F_ALP),        0u },
    { P_D3D8_FMT_L6V5U5,       MTL_FMT_RGBA16_SNORM,    SWZ_RGB1,         BS_PIXEL_FMT_RGBA16_SNORM,       P_D3D8_CONV_L6V5U5_RGBA16S,   2u, 1u, (uint8_t)(F_TEX),                0u },
    { P_D3D8_FMT_YUY2,         BS_CORE_FMT_BGRA8_UNORM, SWZ_RGB1,         BS_PIXEL_FMT_BGRA8_UNORM,        P_D3D8_CONV_YUY2_BGRA8,       2u, 2u, (uint8_t)(F_TEX),                0u },
    { P_D3D8_FMT_UYVY,         BS_CORE_FMT_BGRA8_UNORM, SWZ_RGB1,         BS_PIXEL_FMT_BGRA8_UNORM,        P_D3D8_CONV_UYVY_BGRA8,       2u, 2u, (uint8_t)(F_TEX),                0u },
    { P_D3D8_FMT_A2B10G10R10,  MTL_FMT_RGB10A2_UNORM,   P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_RGB10A2_UNORM,      P_D3D8_CONV_NONE,             4u, 1u, (uint8_t)(F_TEX | F_ALP),        0u },
    { P_D3D8_FMT_G16R16,       MTL_FMT_RG16_UNORM,      SWZ_RG11,         BS_PIXEL_FMT_RG16_UNORM,         P_D3D8_CONV_NONE,             4u, 1u, (uint8_t)(F_TEX),                0u },
    { P_D3D8_FMT_DXT1,         MTL_FMT_BC1_RGBA,        P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_BC1_RGBA,           P_D3D8_CONV_NONE,             8u, 1u, (uint8_t)(F_TEX | F_ALP | F_BC), 0u },
    { P_D3D8_FMT_DXT2,         MTL_FMT_BC2_RGBA,        P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_BC2_RGBA,           P_D3D8_CONV_NONE,            16u, 1u, (uint8_t)(F_TEX | F_ALP | F_BC), 0u },
    { P_D3D8_FMT_DXT3,         MTL_FMT_BC2_RGBA,        P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_BC2_RGBA,           P_D3D8_CONV_NONE,            16u, 1u, (uint8_t)(F_TEX | F_ALP | F_BC), 0u },
    { P_D3D8_FMT_DXT4,         MTL_FMT_BC3_RGBA,        P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_BC3_RGBA,           P_D3D8_CONV_NONE,            16u, 1u, (uint8_t)(F_TEX | F_ALP | F_BC), 0u },
    { P_D3D8_FMT_DXT5,         MTL_FMT_BC3_RGBA,        P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_BC3_RGBA,           P_D3D8_CONV_NONE,            16u, 1u, (uint8_t)(F_TEX | F_ALP | F_BC), 0u },
    { P_D3D8_FMT_D16,          MTL_FMT_DEPTH16_UNORM,   P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_D16_UNORM,          P_D3D8_CONV_NONE,             2u, 1u, (uint8_t)(F_DS),                 0u },
    { P_D3D8_FMT_D16_LOCKABLE, MTL_FMT_DEPTH16_UNORM,   P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_D16_UNORM,          P_D3D8_CONV_NONE,             2u, 1u, (uint8_t)(F_DS),                 0u },
    { P_D3D8_FMT_D32,          BS_CORE_FMT_D32_FLOAT,   P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_D32_FLOAT,          P_D3D8_CONV_NONE,             4u, 1u, (uint8_t)(F_DS),                 0u },
    { P_D3D8_FMT_D24X8,        BS_CORE_FMT_D32_FLOAT,   P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_D32_FLOAT,          P_D3D8_CONV_NONE,             4u, 1u, (uint8_t)(F_DS),                 0u },
    { P_D3D8_FMT_D24S8,        MTL_FMT_DEPTH32_STENC8,  P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_D32_FLOAT_S8_UINT,  P_D3D8_CONV_NONE,             4u, 1u, (uint8_t)(F_DS | F_STN),         0u },
    { P_D3D8_FMT_D24X4S4,      MTL_FMT_DEPTH32_STENC8,  P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_D32_FLOAT_S8_UINT,  P_D3D8_CONV_NONE,             4u, 1u, (uint8_t)(F_DS | F_STN),         0u },
    { P_D3D8_FMT_D15S1,        MTL_FMT_DEPTH32_STENC8,  P_D3D8_SWZ_IDENT, BS_PIXEL_FMT_D32_FLOAT_S8_UINT,  P_D3D8_CONV_NONE,             2u, 1u, (uint8_t)(F_DS | F_STN),         0u },
};

const p_d3d8_fmt_info_t *p_d3d8_fmt_lookup(uint32_t d3d_fmt) {
    for (size_t i = 0u; i < sizeof(kD3d8Formats) / sizeof(kD3d8Formats[0]); i++) {
        if (kD3d8Formats[i].d3d_fmt == d3d_fmt) return &kD3d8Formats[i];
    }
    return nullptr;
}

uint32_t p_d3d8_fmt_block_dim(const p_d3d8_fmt_info_t *f) {
    if (!f || f->bs_fmt == BS_PIXEL_FMT_INVALID || f->bs_fmt >= BS_PIXEL_FMT_COUNT) return 1u;
    uint32_t bw = (uint32_t)kBsFmtInfo[f->bs_fmt].block_w;
    return bw ? bw : 1u;
}

uint32_t p_d3d8_fmt_row_bytes(const p_d3d8_ctx_t *ctx_or_null, const p_d3d8_fmt_info_t *f,
                              uint32_t width, int is_mtl) {
    if (!f || width == 0u || f->bs_fmt == BS_PIXEL_FMT_INVALID || f->bs_fmt >= BS_PIXEL_FMT_COUNT) {
        return 0u;
    }
    const bs_pixel_fmt_info_t *bi = &kBsFmtInfo[f->bs_fmt];
    uint32_t bw  = bi->block_w ? (uint32_t)bi->block_w : 1u;
    uint32_t bpb = (uint32_t)f->d3d_bpb;
    if (is_mtl) {
        bpb = 0u;
        if (ctx_or_null && ctx_or_null->frame.fmt_block_info) {
            uint32_t abw = 1u, abh = 1u;
            bpb = ctx_or_null->frame.fmt_block_info(f->mtl_fmt, &abw, &abh);
            if (bpb > 0u && abw > 0u) bw = abw;
        }
        if (bpb == 0u && ctx_or_null && ctx_or_null->frame.fmt_bpp) {
            bpb = ctx_or_null->frame.fmt_bpp(f->mtl_fmt);
        }
        if (bpb == 0u) {
            bpb = (uint32_t)bi->block_bytes;
        }
    }
    uint32_t cols = (bw > 1u) ? ((width + bw - 1u) / bw) : width;
    return cols * bpb;
}

uint32_t p_d3d8_fmt_row_count(const p_d3d8_fmt_info_t *f, uint32_t height) {
    if (!f || height == 0u || f->bs_fmt == BS_PIXEL_FMT_INVALID || f->bs_fmt >= BS_PIXEL_FMT_COUNT) {
        return 0u;
    }
    uint32_t bh = (uint32_t)kBsFmtInfo[f->bs_fmt].block_h;
    return (bh > 1u) ? ((height + bh - 1u) / bh) : height;
}

/* ============================================================================
 * Bidirectional CPU Row Codecs (strict-aliasing & unaligned-pitch safe)
 * ============================================================================ */
typedef void (*p_d3d8_row_conv_fn)(const uint8_t *s, uint32_t sp, uint8_t *d,
                                   uint32_t dp, uint32_t w, uint32_t rows);

static uint8_t d3d8_exp4(uint32_t v) { return (uint8_t)((v & 0xFu) * 17u); }
static uint8_t d3d8_exp3(uint32_t v) { v &= 7u; return (uint8_t)((v << 5) | (v << 2) | (v >> 1)); }
static uint8_t d3d8_exp2(uint32_t v) { return (uint8_t)((v & 3u) * 85u); }
static uint32_t d3d8_to4(uint8_t v)  { return ((uint32_t)v * 15u + 127u) / 255u; }
static uint8_t d3d8_clip8(int v)     { return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v)); }

static uint16_t d3d8_rd16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static void d3d8_wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)(v >> 8);
}

static int16_t d3d8_snorm8_to_16(int8_t v) {
    int x = (v < -127) ? -127 : (int)v;
    return (int16_t)((x * 32767 + (x < 0 ? -63 : 63)) / 127);
}

static int16_t d3d8_unorm8_to_16(uint8_t v) {
    return (int16_t)(((int)v * 32767 + 127) / 255);
}

static uint8_t d3d8_snorm16_to_8(int16_t v) {
    int x = (v < -32767) ? -32767 : (int)v;
    return (uint8_t)(int8_t)((x * 127 + (x < 0 ? -16383 : 16383)) / 32767);
}

static uint8_t d3d8_snorm16_to_u8(int16_t v) {
    return (uint8_t)(v <= 0 ? 0 : (((int)v * 255 + 16383) / 32767));
}

static int16_t d3d8_snorm5_to_16(uint32_t bits) {
    int x = (int)(bits & 0x1Fu);
    if (x >= 16) x -= 32;
    if (x < -15) x = -15;
    return (int16_t)((x * 32767 + (x < 0 ? -7 : 7)) / 15);
}

static uint32_t d3d8_snorm16_to_5(int16_t v) {
    int x = (v < -32767) ? -32767 : (int)v;
    return (uint32_t)((x * 15 + (x < 0 ? -16383 : 16383)) / 32767) & 0x1Fu;
}

static int16_t d3d8_unorm6_to_16(uint32_t v) {
    return (int16_t)((((int)(v & 0x3Fu)) * 32767 + 31) / 63);
}

static uint32_t d3d8_snorm16_to_u6(int16_t v) {
    return (v <= 0) ? 0u : (uint32_t)(((int)v * 63 + 16383) / 32767);
}

static void conv_argb4_to_mtl(const uint8_t *s, uint32_t sp, uint8_t *d,
                              uint32_t dp, uint32_t w, uint32_t rows, int has_alpha) {
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x++) {
            uint16_t p     = d3d8_rd16(in + (size_t)x * 2u);
            out[x * 4u + 0u] = d3d8_exp4(p);
            out[x * 4u + 1u] = d3d8_exp4((uint32_t)p >> 4);
            out[x * 4u + 2u] = d3d8_exp4((uint32_t)p >> 8);
            out[x * 4u + 3u] = has_alpha ? d3d8_exp4((uint32_t)p >> 12) : 0xFFu;
        }
    }
}

static void conv_argb4_from_mtl(const uint8_t *s, uint32_t sp, uint8_t *d,
                                uint32_t dp, uint32_t w, uint32_t rows, int has_alpha) {
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x++) {
            uint32_t a = has_alpha ? d3d8_to4(in[x * 4u + 3u]) : 0xFu;
            uint16_t p = (uint16_t)((a << 12) | (d3d8_to4(in[x * 4u + 2u]) << 8) |
                                    (d3d8_to4(in[x * 4u + 1u]) << 4) | d3d8_to4(in[x * 4u + 0u]));
            d3d8_wr16(out + (size_t)x * 2u, p);
        }
    }
}

static void conv_a4r4g4b4_to(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t r) {
    conv_argb4_to_mtl(s, sp, d, dp, w, r, 1);
}
static void conv_x4r4g4b4_to(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t r) {
    conv_argb4_to_mtl(s, sp, d, dp, w, r, 0);
}
static void conv_a4r4g4b4_fr(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t r) {
    conv_argb4_from_mtl(s, sp, d, dp, w, r, 1);
}
static void conv_x4r4g4b4_fr(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t r) {
    conv_argb4_from_mtl(s, sp, d, dp, w, r, 0);
}

static void conv_x8l8v8u8_to(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t rows) {
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x++) {
            d3d8_wr16(out + (size_t)x * 8u + 0u, (uint16_t)d3d8_snorm8_to_16((int8_t)in[x * 4u + 0u]));
            d3d8_wr16(out + (size_t)x * 8u + 2u, (uint16_t)d3d8_snorm8_to_16((int8_t)in[x * 4u + 1u]));
            d3d8_wr16(out + (size_t)x * 8u + 4u, (uint16_t)d3d8_unorm8_to_16(in[x * 4u + 2u]));
            d3d8_wr16(out + (size_t)x * 8u + 6u, 32767u);
        }
    }
}

static void conv_x8l8v8u8_fr(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t rows) {
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x++) {
            out[x * 4u + 0u] = d3d8_snorm16_to_8((int16_t)d3d8_rd16(in + (size_t)x * 8u + 0u));
            out[x * 4u + 1u] = d3d8_snorm16_to_8((int16_t)d3d8_rd16(in + (size_t)x * 8u + 2u));
            out[x * 4u + 2u] = d3d8_snorm16_to_u8((int16_t)d3d8_rd16(in + (size_t)x * 8u + 4u));
            out[x * 4u + 3u] = 0u;
        }
    }
}

static void conv_r8g8b8_to(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t rows) {
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x++) {
            out[x * 4u + 0u] = in[x * 3u + 0u];
            out[x * 4u + 1u] = in[x * 3u + 1u];
            out[x * 4u + 2u] = in[x * 3u + 2u];
            out[x * 4u + 3u] = 0xFFu;
        }
    }
}

static void conv_r8g8b8_fr(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t rows) {
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x++) {
            out[x * 3u + 0u] = in[x * 4u + 0u];
            out[x * 3u + 1u] = in[x * 4u + 1u];
            out[x * 3u + 2u] = in[x * 4u + 2u];
        }
    }
}

static void conv_rgb332_to(const uint8_t *s, uint32_t sp, uint8_t *d,
                           uint32_t dp, uint32_t w, uint32_t rows, int has_alpha) {
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x++) {
            uint32_t p       = has_alpha ? (uint32_t)d3d8_rd16(in + (size_t)x * 2u) : (uint32_t)in[x];
            out[x * 4u + 0u] = d3d8_exp2(p);
            out[x * 4u + 1u] = d3d8_exp3(p >> 2);
            out[x * 4u + 2u] = d3d8_exp3(p >> 5);
            out[x * 4u + 3u] = has_alpha ? (uint8_t)(p >> 8) : 0xFFu;
        }
    }
}

static void conv_rgb332_fr(const uint8_t *s, uint32_t sp, uint8_t *d,
                           uint32_t dp, uint32_t w, uint32_t rows, int has_alpha) {
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x++) {
            uint8_t p = (uint8_t)(((uint32_t)(in[x * 4u + 2u] >> 5) << 5) |
                                  ((uint32_t)(in[x * 4u + 1u] >> 5) << 2) |
                                  ((uint32_t)(in[x * 4u + 0u] >> 6)));
            if (has_alpha) {
                out[x * 2u + 0u] = p;
                out[x * 2u + 1u] = in[x * 4u + 3u];
            } else {
                out[x] = p;
            }
        }
    }
}

static void conv_r3g3b2_to(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t r) {
    conv_rgb332_to(s, sp, d, dp, w, r, 0);
}
static void conv_a8r3g3b2_to(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t r) {
    conv_rgb332_to(s, sp, d, dp, w, r, 1);
}
static void conv_r3g3b2_fr(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t r) {
    conv_rgb332_fr(s, sp, d, dp, w, r, 0);
}
static void conv_a8r3g3b2_fr(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t r) {
    conv_rgb332_fr(s, sp, d, dp, w, r, 1);
}

static void conv_a4l4_to(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t rows) {
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x++) {
            out[x * 2u + 0u] = d3d8_exp4(in[x]);
            out[x * 2u + 1u] = d3d8_exp4((uint32_t)in[x] >> 4);
        }
    }
}

static void conv_a4l4_fr(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t rows) {
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x++) {
            out[x] = (uint8_t)(((in[x * 2u + 1u] >> 4) << 4) | (in[x * 2u + 0u] >> 4));
        }
    }
}

static void conv_l6v5u5_to(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t rows) {
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x++) {
            uint32_t p = (uint32_t)d3d8_rd16(in + (size_t)x * 2u);
            d3d8_wr16(out + (size_t)x * 8u + 0u, (uint16_t)d3d8_snorm5_to_16(p));
            d3d8_wr16(out + (size_t)x * 8u + 2u, (uint16_t)d3d8_snorm5_to_16(p >> 5));
            d3d8_wr16(out + (size_t)x * 8u + 4u, (uint16_t)d3d8_unorm6_to_16(p >> 10));
            d3d8_wr16(out + (size_t)x * 8u + 6u, 32767u);
        }
    }
}

static void conv_l6v5u5_fr(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t rows) {
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x++) {
            int16_t q0 = (int16_t)d3d8_rd16(in + (size_t)x * 8u + 0u);
            int16_t q1 = (int16_t)d3d8_rd16(in + (size_t)x * 8u + 2u);
            int16_t q2 = (int16_t)d3d8_rd16(in + (size_t)x * 8u + 4u);
            uint16_t p = (uint16_t)(d3d8_snorm16_to_5(q0) | (d3d8_snorm16_to_5(q1) << 5) |
                                    (d3d8_snorm16_to_u6(q2) << 10));
            d3d8_wr16(out + (size_t)x * 2u, p);
        }
    }
}

static void d3d8_yuv_to_bgra(int y, int u, int v, uint8_t *out) {
    int c = y - 16, d = u - 128, e = v - 128;
    out[0] = d3d8_clip8((298 * c + 516 * d + 128) >> 8);
    out[1] = d3d8_clip8((298 * c - 100 * d - 208 * e + 128) >> 8);
    out[2] = d3d8_clip8((298 * c + 409 * e + 128) >> 8);
    out[3] = 0xFFu;
}

static int d3d8_rgb_to_y(const uint8_t *p) { return ((66 * p[2] + 129 * p[1] + 25 * p[0] + 128) >> 8) + 16; }
static int d3d8_rgb_to_u(const uint8_t *p) { return ((-38 * p[2] - 74 * p[1] + 112 * p[0] + 128) >> 8) + 128; }
static int d3d8_rgb_to_v(const uint8_t *p) { return ((112 * p[2] - 94 * p[1] - 18 * p[0] + 128) >> 8) + 128; }

static void conv_yuv422_to(const uint8_t *s, uint32_t sp, uint8_t *d,
                           uint32_t dp, uint32_t w, uint32_t rows, int uyvy) {
    int iy0 = uyvy ? 1 : 0, iu = uyvy ? 0 : 1, iy1 = uyvy ? 3 : 2, iv = uyvy ? 2 : 3;
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x += 2u) {
            const uint8_t *m = in + (size_t)x * 2u;
            int whole        = (x + 1u < w) ? 1 : 0;
            int u            = (int)m[iu];
            int v            = whole ? (int)m[iv] : 128;
            d3d8_yuv_to_bgra((int)m[iy0], u, v, out + (size_t)x * 4u);
            if (whole) d3d8_yuv_to_bgra((int)m[iy1], u, v, out + (size_t)(x + 1u) * 4u);
        }
    }
}

static void conv_yuv422_fr(const uint8_t *s, uint32_t sp, uint8_t *d,
                           uint32_t dp, uint32_t w, uint32_t rows, int uyvy) {
    int iy0 = uyvy ? 1 : 0, iu = uyvy ? 0 : 1, iy1 = uyvy ? 3 : 2, iv = uyvy ? 2 : 3;
    for (uint32_t y = 0u; y < rows; y++) {
        const uint8_t *in = s + (size_t)y * sp;
        uint8_t *out      = d + (size_t)y * dp;
        for (uint32_t x = 0u; x < w; x += 2u) {
            const uint8_t *p0 = in + (size_t)x * 4u;
            uint8_t *m        = out + (size_t)x * 2u;
            m[iy0] = d3d8_clip8(d3d8_rgb_to_y(p0));
            if (x + 1u < w) {
                const uint8_t *p1 = p0 + 4u;
                m[iy1] = d3d8_clip8(d3d8_rgb_to_y(p1));
                m[iu]  = d3d8_clip8((d3d8_rgb_to_u(p0) + d3d8_rgb_to_u(p1) + 1) >> 1);
                m[iv]  = d3d8_clip8((d3d8_rgb_to_v(p0) + d3d8_rgb_to_v(p1) + 1) >> 1);
            } else {
                m[iu] = d3d8_clip8(d3d8_rgb_to_u(p0));
            }
        }
    }
}

static void conv_yuy2_to(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t r) {
    conv_yuv422_to(s, sp, d, dp, w, r, 0);
}
static void conv_uyvy_to(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t r) {
    conv_yuv422_to(s, sp, d, dp, w, r, 1);
}
static void conv_yuy2_fr(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t r) {
    conv_yuv422_fr(s, sp, d, dp, w, r, 0);
}
static void conv_uyvy_fr(const uint8_t *s, uint32_t sp, uint8_t *d, uint32_t dp, uint32_t w, uint32_t r) {
    conv_yuv422_fr(s, sp, d, dp, w, r, 1);
}

static const p_d3d8_row_conv_fn kConvToMtl[11] = {
    nullptr,          /* P_D3D8_CONV_NONE */
    conv_a4r4g4b4_to, /* P_D3D8_CONV_A4R4G4B4_BGRA8 */
    conv_x4r4g4b4_to, /* P_D3D8_CONV_X4R4G4B4_BGRA8 */
    conv_x8l8v8u8_to, /* P_D3D8_CONV_X8L8V8U8_RGBA16S */
    conv_r8g8b8_to,   /* P_D3D8_CONV_R8G8B8_BGRA8 */
    conv_r3g3b2_to,   /* P_D3D8_CONV_R3G3B2_BGRA8 */
    conv_a8r3g3b2_to, /* P_D3D8_CONV_A8R3G3B2_BGRA8 */
    conv_a4l4_to,     /* P_D3D8_CONV_A4L4_RG8 */
    conv_l6v5u5_to,   /* P_D3D8_CONV_L6V5U5_RGBA16S */
    conv_yuy2_to,     /* P_D3D8_CONV_YUY2_BGRA8 */
    conv_uyvy_to,     /* P_D3D8_CONV_UYVY_BGRA8 */
};

static const p_d3d8_row_conv_fn kConvFromMtl[11] = {
    nullptr,          /* P_D3D8_CONV_NONE */
    conv_a4r4g4b4_fr, /* P_D3D8_CONV_A4R4G4B4_BGRA8 */
    conv_x4r4g4b4_fr, /* P_D3D8_CONV_X4R4G4B4_BGRA8 */
    conv_x8l8v8u8_fr, /* P_D3D8_CONV_X8L8V8U8_RGBA16S */
    conv_r8g8b8_fr,   /* P_D3D8_CONV_R8G8B8_BGRA8 */
    conv_r3g3b2_fr,   /* P_D3D8_CONV_R3G3B2_BGRA8 */
    conv_a8r3g3b2_fr, /* P_D3D8_CONV_A8R3G3B2_BGRA8 */
    conv_a4l4_fr,     /* P_D3D8_CONV_A4L4_RG8 */
    conv_l6v5u5_fr,   /* P_D3D8_CONV_L6V5U5_RGBA16S */
    conv_yuy2_fr,     /* P_D3D8_CONV_YUY2_BGRA8 */
    conv_uyvy_fr,     /* P_D3D8_CONV_UYVY_BGRA8 */
};

void p_d3d8_fmt_convert_to_mtl(const p_d3d8_fmt_info_t *f, const void *src, uint32_t src_pitch,
                               void *dst, uint32_t dst_pitch, uint32_t width, uint32_t rows) {
    if (!f || !src || !dst || width == 0u || rows == 0u) return;
    if (f->conv >= sizeof(kConvToMtl) / sizeof(kConvToMtl[0])) return;
    p_d3d8_row_conv_fn fn = kConvToMtl[f->conv];
    if (fn) {
        fn((const uint8_t *)src, src_pitch, (uint8_t *)dst, dst_pitch, width, rows);
        return;
    }
    uint32_t row_bytes = p_d3d8_fmt_row_bytes(nullptr, f, width, 1);
    const uint8_t *s   = (const uint8_t *)src;
    uint8_t *d         = (uint8_t *)dst;
    for (uint32_t y = 0u; y < rows; y++) {
        (void)bs_mem_copy(nullptr, d + (size_t)y * dst_pitch, dst_pitch,
                          s + (size_t)y * src_pitch, row_bytes);
    }
}

void p_d3d8_fmt_convert_from_mtl(const p_d3d8_fmt_info_t *f, const void *src, uint32_t src_pitch,
                                 void *dst, uint32_t dst_pitch, uint32_t width, uint32_t rows) {
    if (!f || !src || !dst || width == 0u || rows == 0u) return;
    if (f->conv >= sizeof(kConvFromMtl) / sizeof(kConvFromMtl[0])) return;
    p_d3d8_row_conv_fn fn = kConvFromMtl[f->conv];
    if (fn) {
        fn((const uint8_t *)src, src_pitch, (uint8_t *)dst, dst_pitch, width, rows);
        return;
    }
    uint32_t row_bytes = p_d3d8_fmt_row_bytes(nullptr, f, width, 0);
    const uint8_t *s   = (const uint8_t *)src;
    uint8_t *d         = (uint8_t *)dst;
    for (uint32_t y = 0u; y < rows; y++) {
        (void)bs_mem_copy(nullptr, d + (size_t)y * dst_pitch, dst_pitch,
                          s + (size_t)y * src_pitch, row_bytes);
    }
}

/* ============================================================================
 * P8 / A8P8 Palette Expanders (matches D3D8 PALETTEENTRY -> BGRA8 0xAARRGGBB)
 * ============================================================================ */
void p_d3d8_pal_expand_p8(const p_d3d8_pal_entry_t entries[P_D3D8_PALETTE_ENTRIES],
                          const uint8_t *indices, uint32_t *out_bgra, size_t count,
                          int palette_alpha) {
    if (!entries || !indices || !out_bgra) return;
    for (size_t i = 0u; i < count; i++) {
        const p_d3d8_pal_entry_t *c = &entries[indices[i]];
        uint32_t a = palette_alpha ? (uint32_t)c->flags : 0xFFu;
        out_bgra[i] = (a << 24) | ((uint32_t)c->r << 16) | ((uint32_t)c->g << 8) | (uint32_t)c->b;
    }
}

void p_d3d8_pal_expand_a8p8(const p_d3d8_pal_entry_t entries[P_D3D8_PALETTE_ENTRIES],
                            const uint8_t *texels, uint32_t *out_bgra, size_t count) {
    if (!entries || !texels || !out_bgra) return;
    for (size_t i = 0u; i < count; i++) {
        const p_d3d8_pal_entry_t *c = &entries[texels[i * 2u]];
        uint32_t a = (uint32_t)texels[i * 2u + 1u];
        out_bgra[i] = (a << 24) | ((uint32_t)c->r << 16) | ((uint32_t)c->g << 8) | (uint32_t)c->b;
    }
}

/* ============================================================================
 * Temper-Backed Adapter, D3DCAPS8, Display Modes & Format Validation Queries
 * ============================================================================ */
static void d3d8_str_copy(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0u) return;
    size_t i = 0u;
    if (src) {
        while (i + 1u < cap && src[i] != '\0') {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

static uint32_t d3d8_supported_sample_mask(const p_d3d8_ctx_t *ctx) {
    if (!ctx || !ctx->cfg.enable_msaa || !ctx->anvil || !ctx->frame.tile_budget_fits_for) {
        return (1u << 1);
    }
    uint32_t mask = (1u << 1);
    /* Ask Anvil's live Temper-scoped TBDR tile budget whether 2x and 4x BGRA8 fit
     * (Apple7-Apple11 Metal Feature Set Table: 1x, 2x, 4x MSAA). */
    static const uint8_t kSamples[2] = { 2u, 4u };
    for (uint32_t i = 0u; i < 2u; i++) {
        bs_pass_sig_t sig;
        (void)bs_mem_zero(ctx->host_mem, &sig, sizeof(sig));
        sig.color_fmts[0] = (uint16_t)BS_CORE_FMT_BGRA8_UNORM;
        sig.sample_count  = kSamples[i];
        sig.valid         = 1u;
        if (ctx->frame.tile_budget_fits_for(ctx->anvil, &sig, 0u, nullptr)) {
            mask |= (1u << kSamples[i]);
        }
    }
    return mask;
}

static int d3d8_is_display_fmt(uint32_t fmt) {
    return (fmt == P_D3D8_FMT_X8R8G8B8 || fmt == P_D3D8_FMT_R5G6B5) ? 1 : 0;
}

static int d3d8_is_bb_32_fmt(uint32_t fmt) {
    return (fmt == P_D3D8_FMT_X8R8G8B8 || fmt == P_D3D8_FMT_A8R8G8B8) ? 1 : 0;
}

int p_d3d8_svc_get_caps(const p_d3d8_ctx_t *ctx, p_d3d8_caps_t *out_caps) {
    if (!ctx || !out_caps || !ctx->temper_svc || !ctx->temper_svc->profile) {
        return P_D3D8_ERR_INVALID;
    }
    const bs_temper_profile_t *prof = ctx->temper_svc->profile;
    if (prof->max_tex_dim_2d == 0u || prof->max_tex_dim_3d == 0u) {
        return P_D3D8_ERR_INVALID;
    }
    (void)bs_mem_zero(ctx->host_mem, out_caps, sizeof(*out_caps));

    uint32_t max_tex = prof->max_tex_dim_2d;
    if (ctx->cfg.max_tex_dim_override > 0u && ctx->cfg.max_tex_dim_override < max_tex) {
        max_tex = ctx->cfg.max_tex_dim_override;
    }
    uint32_t max_vol = prof->max_tex_dim_3d;
    if (ctx->cfg.max_tex_dim_override > 0u && ctx->cfg.max_tex_dim_override < max_vol) {
        max_vol = ctx->cfg.max_tex_dim_override;
    }
    uint32_t max_stages = P_D3D8_MAX_STAGES;
    if (prof->max_arg_tex_binds > 0u && prof->max_arg_tex_binds < max_stages) {
        max_stages = prof->max_arg_tex_binds;
    }
    if (prof->max_arg_smp_binds > 0u && prof->max_arg_smp_binds < max_stages) {
        max_stages = prof->max_arg_smp_binds;
    }
    uint32_t max_streams = P_D3D8_MAX_STREAMS;
    if (prof->max_vtx_buf_layouts > 0u && prof->max_vtx_buf_layouts < max_streams) {
        max_streams = prof->max_vtx_buf_layouts;
    }
    uint32_t alpha0_errata = 0u;
    if (ctx->temper_svc->vt && ctx->temper_svc->vt->has_feature) {
        alpha0_errata = ctx->temper_svc->vt->has_feature(
            ctx->temper_svc->temper, BS_TEMPER_FEAT_ALPHA0_BORDER_ERRATA) ? 1u : 0u;
    }

    /* Official D3DCAPS8 flags driven by live Temper bounds and D3D8.1 feature parity */
    const uint32_t all_cmp   = 0x000000FFu;
    const uint32_t all_blend = 0x00001FFFu;
    const uint32_t aniso_flt = 0x04000400u; /* MINFANISOTROPIC | MAGFANISOTROPIC */
    const uint32_t all_flt   = 0x03030300u | aniso_flt;
    const uint32_t base_addr = 0x00000037u; /* WRAP|MIRROR|CLAMP|INDEPENDENTUV|MIRRORONCE */

    out_caps->device_type                 = P_D3D8_DEVTYPE_HAL;
    out_caps->adapter_ordinal             = 0u;
    out_caps->caps                        = 0x00020000u; /* D3DCAPS_READ_SCANLINE */
    out_caps->caps2                       = 0x200A0000u; /* CANRENDERWINDOWED|DYNAMICTEXTURES|FULLSCREENGAMMA */
    out_caps->caps3                       = 0x00000020u; /* ALPHA_FULLSCREEN_FLIP_OR_DISCARD */
    out_caps->presentation_intervals      = P_D3D8_PRESENT_INTERVAL_IMMEDIATE | P_D3D8_PRESENT_INTERVAL_ONE;
    out_caps->cursor_caps                 = ctx->cfg.cursor_caps ? 0x00000003u : 0u;
    out_caps->dev_caps                    = 0x01FBFFF0u; /* HW T&L, pure device, RT/quintic/N-patches */
    out_caps->primitive_misc_caps         = 0x00000CF6u; /* MASKZ|CULL*|COLORWRITEENABLE|BLENDOP|TSSARGTEMP|LINEPATTERNREP */
    out_caps->raster_caps                 = 0x00376199u; /* ZTEST|DITHER|FOG*|LODBIAS|ZBIAS|ANISO|WBUFFER|PAT */
    out_caps->z_cmp_caps                  = all_cmp;
    out_caps->alpha_cmp_caps              = all_cmp;
    out_caps->src_blend_caps              = all_blend;
    out_caps->dest_blend_caps             = all_blend;
    out_caps->shade_caps                  = 0x00084208u; /* COLOR|SPECULAR|ALPHA|FOG Gouraud */
    out_caps->texture_caps                = 0x0001EC85u; /* PERSPECTIVE|ALPHA|MIPMAP|ALPHAPALETTE|PROJ|CUBE|VOL */
    out_caps->texture_filter_caps         = all_flt;
    out_caps->cube_texture_filter_caps    = all_flt;
    out_caps->volume_texture_filter_caps  = all_flt & ~aniso_flt;
    out_caps->texture_address_caps        = base_addr | 0x08u; /* + BORDER */
    out_caps->volume_texture_address_caps = base_addr;
    out_caps->line_caps                   = 0x0000001Fu;
    out_caps->max_texture_width           = max_tex;
    out_caps->max_texture_height          = max_tex;
    out_caps->max_volume_extent           = max_vol;
    out_caps->max_texture_repeat          = max_tex;
    out_caps->max_texture_aspect_ratio    = max_tex;
    out_caps->max_anisotropy              = 16u;
    out_caps->max_vertex_w                = 1e10f;
    out_caps->guard_band_left             = -32768.0f;
    out_caps->guard_band_top              = -32768.0f;
    out_caps->guard_band_right            = 32768.0f;
    out_caps->guard_band_bottom           = 32768.0f;
    out_caps->extents_adjust              = 0.0f;
    out_caps->stencil_caps                = 0x000000FFu;
    out_caps->fvf_caps                    = (max_stages & 0xFFFFu) | 0x00100000u; /* + PSIZE */
    out_caps->texture_op_caps             = 0x03FFFFFFu; /* All 26 D3DTEXOPCAPS_* ops */
    out_caps->max_texture_blend_stages    = max_stages;
    out_caps->max_simultaneous_textures   = max_stages;
    out_caps->vertex_processing_caps      = 0x0000007Bu; /* TEXGEN|MATSRC7|DIR|POS|LOCALVIEWER|TWEENING */
    out_caps->max_active_lights           = P_D3D8_MAX_LIGHTS;
    out_caps->max_user_clip_planes        = P_D3D8_MAX_CLIP_PLANES;
    out_caps->max_vertex_blend_matrices   = 4u;
    out_caps->max_vertex_blend_matrix_index = P_D3D8_MAX_WORLD_MATS - 1u;
    out_caps->max_point_size              = 256.0f;
    out_caps->max_primitive_count         = 0x00FFFFFFu;
    out_caps->max_vertex_index            = 0x00FFFFFFu;
    out_caps->max_streams                 = max_streams;
    out_caps->max_stream_stride           = 508u;
    out_caps->vertex_shader_version       = 0xFFFE0101u; /* D3DVS_VERSION(1, 1) */
    out_caps->max_vertex_shader_const     = P_D3D8_MAX_VS_CONSTS;
    out_caps->pixel_shader_version        = 0xFFFF0104u; /* D3DPS_VERSION(1, 4) */
    out_caps->max_pixel_shader_value      = 8.0f;
    out_caps->supported_sample_mask       = d3d8_supported_sample_mask(ctx);
    out_caps->alpha0_border_errata        = alpha0_errata;
    return P_D3D8_OK;
}

int p_d3d8_svc_get_adapter_id(const p_d3d8_ctx_t *ctx, p_d3d8_adapter_id_t *out_id) {
    if (!ctx || !out_id || !ctx->temper_svc || !ctx->temper_svc->profile) {
        return P_D3D8_ERR_INVALID;
    }
    const bs_temper_profile_t *prof = ctx->temper_svc->profile;
    (void)bs_mem_zero(ctx->host_mem, out_id, sizeof(*out_id));

    d3d8_str_copy(out_id->driver, sizeof(out_id->driver), "d3d8.dll");
    const char *desc = (prof->chip_name[0] != '\0') ? prof->chip_name : "Blacksmith Apple Silicon (Metal 4)";
    d3d8_str_copy(out_id->description, sizeof(out_id->description), desc);

    out_id->driver_ver_high = 0x00080001u; /* 8.1 */
    out_id->driver_ver_low  = 0x00000001u;
    out_id->vendor_id       = 0x106Bu;     /* Apple Inc. PCI vendor ID */
    out_id->device_id       = 0xD380u | (prof->apple_gpu_family & 0xFu);
    out_id->subsys_id       = 0u;
    out_id->revision        = prof->apple_gpu_family;
    out_id->whql_level      = 0u;
    out_id->video_mem_bytes = prof->recommended_working_set
                                  ? prof->recommended_working_set
                                  : prof->phys_mem_bytes;

    uint64_t h_lo = BS_HASH_FNV64_SEED;
    uint64_t h_hi = BS_HASH_FNV64_SEED ^ 0x9E3779B97F4A7C15ull;
    bs_hash128_bytes(&h_lo, &h_hi, prof->temper_id, sizeof(prof->temper_id));
    bs_hash128_bytes(&h_lo, &h_hi, prof->gpu_arch, sizeof(prof->gpu_arch));
    (void)bs_mem_copy(ctx->host_mem, out_id->guid, 8u, &h_lo, 8u);
    (void)bs_mem_copy(ctx->host_mem, out_id->guid + 8u, 8u, &h_hi, 8u);
    return P_D3D8_OK;
}

typedef struct d3d8_mode_wh {
    uint32_t w;
    uint32_t h;
} d3d8_mode_wh_t;

static const d3d8_mode_wh_t kClassicModes[] = {
    {  640u,  480u }, {  800u,  600u }, { 1024u,  768u }, { 1280u,  720u },
    { 1280u,  960u }, { 1280u, 1024u }, { 1366u,  768u }, { 1440u,  900u },
    { 1600u,  900u }, { 1600u, 1200u }, { 1920u, 1080u }, { 2560u, 1440u },
    { 3840u, 2160u },
};

static uint32_t d3d8_collect_resolutions(const p_d3d8_ctx_t *ctx, d3d8_mode_wh_t *wh_out,
                                         uint32_t wh_cap, uint32_t *out_hz) {
    uint32_t dw = 0u, dh = 0u, hz = 60u;
    p_d3d8_host_display_metrics(ctx, &dw, &dh, &hz);
    *out_hz = hz;

    uint32_t n       = 0u;
    int      has_cur = 0;
    for (size_t i = 0u; i < sizeof(kClassicModes) / sizeof(kClassicModes[0]); i++) {
        if (kClassicModes[i].w <= dw && kClassicModes[i].h <= dh && n < wh_cap) {
            wh_out[n++] = kClassicModes[i];
            if (kClassicModes[i].w == dw && kClassicModes[i].h == dh) has_cur = 1;
        }
    }
    if (!has_cur && n < wh_cap) {
        wh_out[n].w = dw;
        wh_out[n].h = dh;
        n++;
    }
    return n;
}

uint32_t p_d3d8_svc_enum_modes(const p_d3d8_ctx_t *ctx, p_d3d8_display_mode_t *out, uint32_t cap) {
    if (!ctx) return 0u;
    d3d8_mode_wh_t sizes[16];
    uint32_t       hz    = 60u;
    uint32_t       count = d3d8_collect_resolutions(ctx, sizes, 16u, &hz);
    uint32_t       total = count * 2u;
    if (!out || cap == 0u) return total;

    static const uint32_t kModeFmts[2] = { P_D3D8_FMT_X8R8G8B8, P_D3D8_FMT_R5G6B5 };
    uint32_t written = 0u;
    for (uint32_t fi = 0u; fi < 2u; fi++) {
        for (uint32_t si = 0u; si < count && written < cap; si++) {
            out[written].width        = sizes[si].w;
            out[written].height       = sizes[si].h;
            out[written].refresh_rate = hz;
            out[written].format       = kModeFmts[fi];
            written++;
        }
    }
    return total;
}

int p_d3d8_svc_get_display_mode(const p_d3d8_ctx_t *ctx, p_d3d8_display_mode_t *out_mode) {
    if (!ctx || !out_mode) return P_D3D8_ERR_INVALID;
    uint32_t dw = 0u, dh = 0u, hz = 60u;
    p_d3d8_host_display_metrics(ctx, &dw, &dh, &hz);
    out_mode->width        = dw;
    out_mode->height       = dh;
    out_mode->refresh_rate = hz;
    out_mode->format       = P_D3D8_FMT_X8R8G8B8;
    return P_D3D8_OK;
}

int p_d3d8_svc_check_device_type(const p_d3d8_ctx_t *ctx, uint32_t disp_fmt,
                                 uint32_t bb_fmt, uint32_t windowed) {
    if (!ctx) return P_D3D8_ERR_INVALID;
    if (!d3d8_is_display_fmt(disp_fmt)) return P_D3D8_ERR_NOTAVAIL;
    if (windowed && disp_fmt != P_D3D8_FMT_X8R8G8B8) return P_D3D8_ERR_NOTAVAIL;
    int ok = (disp_fmt == P_D3D8_FMT_R5G6B5) ? (bb_fmt == P_D3D8_FMT_R5G6B5)
                                             : d3d8_is_bb_32_fmt(bb_fmt);
    return ok ? P_D3D8_OK : P_D3D8_ERR_NOTAVAIL;
}

int p_d3d8_svc_check_device_format(const p_d3d8_ctx_t *ctx, uint32_t adapter_fmt,
                                   uint32_t usage, uint32_t rtype, uint32_t fmt) {
    if (!ctx || !ctx->temper_svc || !d3d8_is_display_fmt(adapter_fmt)) return P_D3D8_ERR_NOTAVAIL;
    const p_d3d8_fmt_info_t *f = p_d3d8_fmt_lookup(fmt);
    if (!f) return P_D3D8_ERR_NOTAVAIL;
    if ((f->flags & F_BC) != 0u && ctx->temper_svc->vt && ctx->temper_svc->vt->has_feature) {
        if (!ctx->temper_svc->vt->has_feature(ctx->temper_svc->temper,
                                              BS_TEMPER_FEAT_BC_COMPRESSION)) {
            return P_D3D8_ERR_NOTAVAIL;
        }
    }
    if ((usage & P_D3D8_USAGE_RENDERTARGET) != 0u && (f->flags & F_RT) == 0u) {
        return P_D3D8_ERR_NOTAVAIL;
    }
    if ((usage & P_D3D8_USAGE_DEPTHSTENCIL) != 0u) {
        return ((f->flags & F_DS) != 0u && rtype == P_D3D8_RTYPE_SURFACE)
                   ? P_D3D8_OK : P_D3D8_ERR_NOTAVAIL;
    }
    if ((f->flags & F_PAL) != 0u &&
        rtype != P_D3D8_RTYPE_SURFACE && rtype != P_D3D8_RTYPE_TEXTURE) {
        return P_D3D8_ERR_NOTAVAIL;
    }
    if (rtype == P_D3D8_RTYPE_SURFACE) return P_D3D8_OK;
    if (rtype == P_D3D8_RTYPE_TEXTURE || rtype == P_D3D8_RTYPE_CUBETEXTURE) {
        return ((f->flags & F_TEX) != 0u) ? P_D3D8_OK : P_D3D8_ERR_NOTAVAIL;
    }
    if (rtype == P_D3D8_RTYPE_VOLUMETEXTURE) {
        return ((f->flags & F_TEX) != 0u && p_d3d8_fmt_block_dim(f) == 1u &&
                (usage & P_D3D8_USAGE_RENDERTARGET) == 0u)
                   ? P_D3D8_OK : P_D3D8_ERR_NOTAVAIL;
    }
    return P_D3D8_ERR_NOTAVAIL;
}

int p_d3d8_svc_check_depth_stencil(const p_d3d8_ctx_t *ctx, uint32_t adapter_fmt,
                                   uint32_t rt_fmt, uint32_t ds_fmt) {
    if (!ctx || !d3d8_is_display_fmt(adapter_fmt)) return P_D3D8_ERR_NOTAVAIL;
    const p_d3d8_fmt_info_t *r = p_d3d8_fmt_lookup(rt_fmt);
    const p_d3d8_fmt_info_t *d = p_d3d8_fmt_lookup(ds_fmt);
    if (!r || (r->flags & F_RT) == 0u) return P_D3D8_ERR_NOTAVAIL;
    if (!d || (d->flags & F_DS) == 0u) return P_D3D8_ERR_NOTAVAIL;
    return P_D3D8_OK;
}

int p_d3d8_svc_check_multisample(const p_d3d8_ctx_t *ctx, uint32_t fmt, uint32_t samples) {
    if (!ctx) return P_D3D8_ERR_INVALID;
    const p_d3d8_fmt_info_t *f = p_d3d8_fmt_lookup(fmt);
    if (!f) return P_D3D8_ERR_NOTAVAIL;
    if (samples == 0u || samples == 1u) return P_D3D8_OK;
    uint32_t mask = d3d8_supported_sample_mask(ctx);
    if (samples > 16u || (mask & (1u << samples)) == 0u) return P_D3D8_ERR_NOTAVAIL;
    if ((f->flags & (F_RT | F_DS)) == 0u) return P_D3D8_ERR_NOTAVAIL;
    return P_D3D8_OK;
}
