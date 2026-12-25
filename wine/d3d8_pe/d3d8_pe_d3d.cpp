/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_d3d.cpp
 * Freestanding C++20 IDirect3D8 COM method implementations (Kind 2 shell).
 */
#include "d3d8_pe_d3d.hpp"

#include "d3d8_pe_bridge.hpp"
#include "p_d3d8_wire.h"

namespace d3d8::pe {

D3D8Object::D3D8Object(uint32_t sdk_version) noexcept : sdk_version_(sdk_version) {}

HRESULT STDMETHODCALLTYPE D3D8Object::RegisterSoftwareDevice(void *init_fn) {
    return init_fn ? D3D_OK : D3DERR_INVALIDCALL;
}

UINT STDMETHODCALLTYPE D3D8Object::GetAdapterCount() {
    p_d3d8_wire_ping_req_t req{sdk_version_, 0xD3D80001u};
    p_d3d8_wire_ping_rep_t rep{};
    uint32_t out_len = 0u;
    BridgeCall call{P_D3D8_OP_PING, &req, static_cast<uint32_t>(sizeof(req)),
                    &rep, static_cast<uint32_t>(sizeof(rep)), &out_len, 0u};
    (void)bridge_call(call);
    return 1u;
}

HRESULT STDMETHODCALLTYPE D3D8Object::GetAdapterIdentifier(UINT adapter, DWORD,
                                                           D3DADAPTER_IDENTIFIER8 *out_id) {
    if (adapter != D3DADAPTER_DEFAULT || !out_id) return D3DERR_INVALIDCALL;
    bs_wine_patron_zero(out_id, sizeof(*out_id));
    return D3DERR_NOTAVAILABLE;
}

UINT STDMETHODCALLTYPE D3D8Object::GetAdapterModeCount(UINT adapter) {
    return (adapter == D3DADAPTER_DEFAULT) ? 0u : 0u;
}

HRESULT STDMETHODCALLTYPE D3D8Object::EnumAdapterModes(UINT adapter, UINT,
                                                       D3DDISPLAYMODE *out_mode) {
    if (adapter != D3DADAPTER_DEFAULT || !out_mode) return D3DERR_INVALIDCALL;
    return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE D3D8Object::GetAdapterDisplayMode(UINT adapter,
                                                            D3DDISPLAYMODE *out_mode) {
    if (adapter != D3DADAPTER_DEFAULT || !out_mode) return D3DERR_INVALIDCALL;
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE D3D8Object::CheckDeviceType(UINT adapter, D3DDEVTYPE, D3DFORMAT,
                                                      D3DFORMAT, BOOL) {
    return (adapter == D3DADAPTER_DEFAULT) ? D3DERR_NOTAVAILABLE : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE D3D8Object::CheckDeviceFormat(UINT adapter, D3DDEVTYPE, D3DFORMAT,
                                                        DWORD, D3DRESOURCETYPE, D3DFORMAT) {
    return (adapter == D3DADAPTER_DEFAULT) ? D3DERR_NOTAVAILABLE : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE D3D8Object::CheckDeviceMultiSampleType(UINT adapter, D3DDEVTYPE,
                                                                 D3DFORMAT, BOOL,
                                                                 D3DMULTISAMPLE_TYPE) {
    return (adapter == D3DADAPTER_DEFAULT) ? D3DERR_NOTAVAILABLE : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE D3D8Object::CheckDepthStencilMatch(UINT adapter, D3DDEVTYPE, D3DFORMAT,
                                                             D3DFORMAT, D3DFORMAT) {
    return (adapter == D3DADAPTER_DEFAULT) ? D3DERR_NOTAVAILABLE : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE D3D8Object::GetDeviceCaps(UINT adapter, D3DDEVTYPE, D3DCAPS8 *out_caps) {
    if (adapter != D3DADAPTER_DEFAULT || !out_caps) return D3DERR_INVALIDCALL;
    return D3DERR_NOTAVAILABLE;
}

HMONITOR STDMETHODCALLTYPE D3D8Object::GetAdapterMonitor(UINT adapter) {
    return (adapter == D3DADAPTER_DEFAULT) ? reinterpret_cast<HMONITOR>(static_cast<uintptr_t>(1u))
                                           : nullptr;
}

HRESULT STDMETHODCALLTYPE D3D8Object::CreateDevice(UINT adapter, D3DDEVTYPE, HWND, DWORD,
                                                   D3DPRESENT_PARAMETERS *pp,
                                                   IDirect3DDevice8 **out_dev) {
    if (out_dev) *out_dev = nullptr;
    if (adapter != D3DADAPTER_DEFAULT || !pp || !out_dev) return D3DERR_INVALIDCALL;
    return D3DERR_NOTAVAILABLE;
}

IDirect3D8 *create_d3d8(uint32_t sdk_version) noexcept {
    return create_com<D3D8Object>(sdk_version);
}

} // namespace d3d8::pe
