/*
 * d3d8.patron/src/p_d3d8_resources_priv.hpp
 * Internal ResourceMgr entry definitions shared between p_d3d8_resources.cpp
 * and p_d3d8_resources_io.cpp.
 */
#ifndef P_D3D8_RESOURCES_PRIV_HPP
#define P_D3D8_RESOURCES_PRIV_HPP

#include "p_d3d8_resources.hpp"

namespace d3d8 {

struct ResourceMgr::BufEntry {
    uint32_t             handle, dev_h, byte_size, usage, fvf, format, pool, is_index;
    ForgeBufGuard        gpu;
    bs_mem::Vec<uint8_t> shadow;
};

struct ResourceMgr::TexEntry {
    uint32_t             handle, dev_h, kind, width, height, depth, levels;
    uint32_t             usage, format, pool, lockable;
    ForgeTexGuard        gpu;
    bs_mem::Vec<uint8_t> shadow;
    uint32_t             pin_count = 0u;
    bool                 destroy_pending = false;
};

} // namespace d3d8

#endif /* P_D3D8_RESOURCES_PRIV_HPP */
