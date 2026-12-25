/*
 * d3d8.patron/src/p_d3d8_convert.hpp
 * Table-driven legacy DirectX 8 pixel and 8-bit palette row converter into
 * native Metal 4 BGRA8Unorm / RGBA8Snorm staging buffers.
 */
#ifndef P_D3D8_CONVERT_HPP
#define P_D3D8_CONVERT_HPP

#include "p_d3d8_formats.hpp"

#include <cstdint>

namespace d3d8 {

struct ConvertRect {
    const FormatDesc *fmt;
    const uint8_t    *src;
    uint32_t          src_pitch;
    uint8_t          *dst;
    uint32_t          dst_pitch;
    uint32_t          width;
    uint32_t          height;
    const uint32_t   *palette; /* Optional 256-entry PALETTEENTRY RGBA32 bank */
};

bool convert_surface_rows(const ConvertRect &r) noexcept;

} // namespace d3d8

#endif /* P_D3D8_CONVERT_HPP */
