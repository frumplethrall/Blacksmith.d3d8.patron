/*
 * d3d8.patron/src/p_d3d8_formats.hpp
 * Single-source constexpr table of all 39 official DirectX 8.0 / 8.1 pixel formats
 * mapped to Blacksmith Core / Metal 4 formats, byte metrics, and usage flags.
 */
#ifndef P_D3D8_FORMATS_HPP
#define P_D3D8_FORMATS_HPP

#include "bs_abi_formats.h"
#include "bs_core_abi.h"
#include "p_d3d8_wire.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace d3d8 {

enum FmtFlags : uint8_t {
    kFmtTex     = 1u << 0, /* Valid for 2D/Cube/Volume texture sampling */
    kFmtRt      = 1u << 1, /* Valid for render target / backbuffer */
    kFmtDisplay = 1u << 2, /* Valid for fullscreen / adapter display mode */
    kFmtDepth   = 1u << 3, /* Depth attachment */
    kFmtStencil = 1u << 4, /* Stencil attachment */
    kFmtBcn     = 1u << 5, /* 4x4 DXT/BC block-compressed */
    kFmtConv    = 1u << 6, /* CPU-expanded into mtl_fmt on Kind 4 upload */
    kFmtDx81    = 1u << 7, /* Added in DirectX 8.1 (SDK 220) */
};

enum ConvKind : uint8_t {
    kConvNone = 0u, kConvRgb24, kConvX8R8G8B8, kConvX1R5G5B5, kConvA1R5G5B5, kConvA4R4G4B4,
    kConvX4R4G4B4, kConvR3G3B2, kConvA8R3G3B2, kConvP8, kConvA8P8, kConvL8,
    kConvA8L8, kConvA4L4, kConvL6V5U5, kConvX8L8V8U8, kConvW11V11U10,
    kConvA2W10V10U10, kConvUyvy, kConvYuy2, kConvCount,
};

struct FormatDesc {
    uint32_t d3d_fmt;
    uint32_t mtl_fmt;
    uint8_t  bs_fmt;
    uint8_t  src_bytes; /* Bytes per pixel, or bytes per 4x4 block if kFmtBcn */
    uint8_t  block_dim; /* 1 for linear, 4 for DXT1..DXT5 */
    uint8_t  flags;
    ConvKind conv = kConvNone;
};

constexpr uint8_t kDispRt = kFmtTex | kFmtRt | kFmtDisplay;
constexpr uint8_t kTexRt  = kFmtTex | kFmtRt;
constexpr uint8_t kConvRt = kFmtTex | kFmtRt | kFmtConv;

constexpr std::array<FormatDesc, 39> kFormatTable = {{
    {P_D3D8_FMT_R8G8B8,       80u,  BS_PIXEL_FMT_BGRA8_UNORM,       3u,  1u, kConvRt, kConvRgb24},
    {P_D3D8_FMT_A8R8G8B8,     80u,  BS_PIXEL_FMT_BGRA8_UNORM,       4u,  1u, kTexRt, kConvNone},
    {P_D3D8_FMT_X8R8G8B8,     80u,  BS_PIXEL_FMT_BGRA8_UNORM,       4u,  1u, kDispRt | kFmtConv, kConvX8R8G8B8},
    {P_D3D8_FMT_R5G6B5,       40u,  BS_PIXEL_FMT_B5G6R5_UNORM,      2u,  1u, kDispRt, kConvNone},
    {P_D3D8_FMT_X1R5G5B5,     80u,  BS_PIXEL_FMT_BGRA8_UNORM,       2u,  1u, kDispRt | kFmtConv, kConvX1R5G5B5},
    {P_D3D8_FMT_A1R5G5B5,     80u,  BS_PIXEL_FMT_BGRA8_UNORM,       2u,  1u, kConvRt, kConvA1R5G5B5},
    {P_D3D8_FMT_A4R4G4B4,     80u,  BS_PIXEL_FMT_BGRA8_UNORM,       2u,  1u, kConvRt, kConvA4R4G4B4},
    {P_D3D8_FMT_R3G3B2,       80u,  BS_PIXEL_FMT_BGRA8_UNORM,       1u,  1u, kFmtTex | kFmtConv, kConvR3G3B2},
    {P_D3D8_FMT_A8,           1u,   BS_PIXEL_FMT_A8_UNORM,          1u,  1u, kFmtTex, kConvNone},
    {P_D3D8_FMT_A8R3G3B2,     80u,  BS_PIXEL_FMT_BGRA8_UNORM,       2u,  1u, kFmtTex | kFmtConv, kConvA8R3G3B2},
    {P_D3D8_FMT_X4R4G4B4,     80u,  BS_PIXEL_FMT_BGRA8_UNORM,       2u,  1u, kConvRt, kConvX4R4G4B4},
    {P_D3D8_FMT_A2B10G10R10,  90u,  BS_PIXEL_FMT_RGB10A2_UNORM,     4u,  1u, kTexRt | kFmtDx81, kConvNone},
    {P_D3D8_FMT_G16R16,       60u,  BS_PIXEL_FMT_RG16_UNORM,        4u,  1u, kTexRt | kFmtDx81, kConvNone},
    {P_D3D8_FMT_A8P8,         80u,  BS_PIXEL_FMT_BGRA8_UNORM,       2u,  1u, kFmtTex | kFmtConv, kConvA8P8},
    {P_D3D8_FMT_P8,           80u,  BS_PIXEL_FMT_BGRA8_UNORM,       1u,  1u, kFmtTex | kFmtConv, kConvP8},
    {P_D3D8_FMT_L8,           80u,  BS_PIXEL_FMT_BGRA8_UNORM,       1u,  1u, kFmtTex | kFmtConv, kConvL8},
    {P_D3D8_FMT_A8L8,         80u,  BS_PIXEL_FMT_BGRA8_UNORM,       2u,  1u, kFmtTex | kFmtConv, kConvA8L8},
    {P_D3D8_FMT_A4L4,         80u,  BS_PIXEL_FMT_BGRA8_UNORM,       1u,  1u, kFmtTex | kFmtConv, kConvA4L4},
    {P_D3D8_FMT_V8U8,         32u,  BS_PIXEL_FMT_RG8_SNORM,         2u,  1u, kFmtTex, kConvNone},
    {P_D3D8_FMT_L6V5U5,       72u,  BS_PIXEL_FMT_RGBA8_SNORM,       2u,  1u, kFmtTex | kFmtConv, kConvL6V5U5},
    {P_D3D8_FMT_X8L8V8U8,     72u,  BS_PIXEL_FMT_RGBA8_SNORM,       4u,  1u, kFmtTex | kFmtConv, kConvX8L8V8U8},
    {P_D3D8_FMT_Q8W8V8U8,     72u,  BS_PIXEL_FMT_RGBA8_SNORM,       4u,  1u, kFmtTex, kConvNone},
    {P_D3D8_FMT_V16U16,       62u,  BS_PIXEL_FMT_RG16_SNORM,        4u,  1u, kFmtTex, kConvNone},
    {P_D3D8_FMT_W11V11U10,    72u,  BS_PIXEL_FMT_RGBA8_SNORM,       4u,  1u, kFmtTex | kFmtConv, kConvW11V11U10},
    {P_D3D8_FMT_A2W10V10U10,  72u,  BS_PIXEL_FMT_RGBA8_SNORM,       4u,  1u,
     kFmtTex | kFmtConv | kFmtDx81, kConvA2W10V10U10},
    {P_D3D8_FMT_UYVY,         80u,  BS_PIXEL_FMT_BGRA8_UNORM,       2u,  1u, kFmtTex | kFmtConv, kConvUyvy},
    {P_D3D8_FMT_YUY2,         80u,  BS_PIXEL_FMT_BGRA8_UNORM,       2u,  1u, kFmtTex | kFmtConv, kConvYuy2},
    {P_D3D8_FMT_DXT1,         130u, BS_PIXEL_FMT_BC1_RGBA,          8u,  4u, kFmtTex | kFmtBcn},
    {P_D3D8_FMT_DXT2,         132u, BS_PIXEL_FMT_BC2_RGBA,          16u, 4u, kFmtTex | kFmtBcn},
    {P_D3D8_FMT_DXT3,         132u, BS_PIXEL_FMT_BC2_RGBA,          16u, 4u, kFmtTex | kFmtBcn},
    {P_D3D8_FMT_DXT4,         134u, BS_PIXEL_FMT_BC3_RGBA,          16u, 4u, kFmtTex | kFmtBcn},
    {P_D3D8_FMT_DXT5,         134u, BS_PIXEL_FMT_BC3_RGBA,          16u, 4u, kFmtTex | kFmtBcn},
    {P_D3D8_FMT_D16_LOCKABLE, 250u, BS_PIXEL_FMT_D16_UNORM,         2u,  1u, kFmtDepth},
    {P_D3D8_FMT_D32,          252u, BS_PIXEL_FMT_D32_FLOAT,         4u,  1u, kFmtDepth},
    {P_D3D8_FMT_D15S1,        260u, BS_PIXEL_FMT_D32_FLOAT_S8_UINT, 2u,  1u, kFmtDepth | kFmtStencil},
    {P_D3D8_FMT_D24S8,        260u, BS_PIXEL_FMT_D32_FLOAT_S8_UINT, 4u,  1u, kFmtDepth | kFmtStencil},
    {P_D3D8_FMT_D24X8,        260u, BS_PIXEL_FMT_D32_FLOAT_S8_UINT, 4u,  1u, kFmtDepth},
    {P_D3D8_FMT_D24X4S4,      260u, BS_PIXEL_FMT_D32_FLOAT_S8_UINT, 4u,  1u, kFmtDepth | kFmtStencil},
    {P_D3D8_FMT_D16,          250u, BS_PIXEL_FMT_D16_UNORM,         2u,  1u, kFmtDepth},
}};

consteval bool verify_format_table() noexcept {
    for (size_t i = 0u; i < kFormatTable.size(); ++i) {
        if (kFormatTable[i].mtl_fmt == 0u || kFormatTable[i].src_bytes == 0u) return false;
        if (kFormatTable[i].block_dim != 1u && kFormatTable[i].block_dim != 4u) return false;
        for (size_t j = i + 1u; j < kFormatTable.size(); ++j) {
            if (kFormatTable[i].d3d_fmt == kFormatTable[j].d3d_fmt) return false;
        }
    }
    return true;
}
static_assert(verify_format_table(), "kFormatTable must contain 39 unique valid DX8 formats");

constexpr const FormatDesc *find_format(uint32_t d3d_fmt) noexcept {
    for (const auto &entry : kFormatTable) {
        if (entry.d3d_fmt == d3d_fmt) return &entry;
    }
    return nullptr;
}

constexpr uint32_t calc_row_pitch(const FormatDesc &fmt, uint32_t width) noexcept {
    uint32_t blocks_x = (width + fmt.block_dim - 1u) / fmt.block_dim;
    return (blocks_x > 0u ? blocks_x : 1u) * fmt.src_bytes;
}

constexpr uint32_t calc_dst_row_pitch(const FormatDesc &fmt, uint32_t width) noexcept {
    if ((fmt.flags & kFmtConv) != 0u) return width * 4u;
    return calc_row_pitch(fmt, width);
}

constexpr uint32_t calc_surface_bytes(const FormatDesc &fmt, uint32_t w, uint32_t h) noexcept {
    uint32_t rows = (h + fmt.block_dim - 1u) / fmt.block_dim;
    return calc_row_pitch(fmt, w) * (rows > 0u ? rows : 1u);
}

constexpr uint32_t calc_mip_levels(uint32_t w, uint32_t h, uint32_t d, uint32_t req) noexcept {
    uint32_t m = (w > h) ? w : h;
    if (d > m) m = d;
    uint32_t full = 1u;
    while (m > 1u) {
        m >>= 1u;
        ++full;
    }
    return (req == 0u || req > full) ? full : req;
}

} // namespace d3d8

#endif /* P_D3D8_FORMATS_HPP */
