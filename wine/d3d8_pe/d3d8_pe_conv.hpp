/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_conv.hpp
 * Shared freestanding C++20 Win32 <-> Wire conversion & typed RPC call helpers.
 */
#ifndef D3D8_PE_CONV_HPP
#define D3D8_PE_CONV_HPP

#include "d3d8_pe_bridge.hpp"
#include "d3d8_pe_com.hpp"
#include "p_d3d8_wire.h"

#include <cstdint>

namespace d3d8::pe {

template <typename Req, typename Rep>
inline bool rpc_call_ptr(uint32_t sub_op, const Req &req, Rep &rep,
                         uint32_t ptr_mask) noexcept {
    uint32_t out_len = 0u;
    BridgeCall bc{
        sub_op, &req, static_cast<uint32_t>(sizeof(Req)),
        &rep, static_cast<uint32_t>(sizeof(Rep)), &out_len, ptr_mask,
    };
    return bridge_call(bc) == 0 && out_len >= sizeof(Rep);
}

template <typename Req, typename Rep>
inline bool rpc_call(uint32_t sub_op, const Req &req, Rep &rep) noexcept {
    return rpc_call_ptr(sub_op, req, rep, 0u);
}

void pp_to_wire(const D3DPRESENT_PARAMETERS &in, HWND focus_wnd,
                p_d3d8_wire_pp_t &out) noexcept;
void pp_from_wire(const p_d3d8_wire_pp_t &in, D3DPRESENT_PARAMETERS &out) noexcept;
void caps_from_wire(const p_d3d8_wire_caps_rep_t &w, D3DCAPS8 &out) noexcept;
void present_to_wire(uint32_t dev_h, uint32_t sc_h, const RECT *src, const RECT *dst,
                     HWND override_wnd, p_d3d8_wire_present_req_t &out) noexcept;

} // namespace d3d8::pe

#endif /* D3D8_PE_CONV_HPP */
