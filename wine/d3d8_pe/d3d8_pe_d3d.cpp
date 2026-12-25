/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_d3d.cpp
 * Freestanding C++20 IDirect3D8 COM methods wired to Kind 3 Guest RPC.
 */
#include "d3d8_pe_d3d.hpp"

#include "d3d8_pe_conv.hpp"
#include "d3d8_pe_device.hpp"

namespace d3d8::pe {
namespace {

void copy_bytes(void *dst, const void *src, size_t n) noexcept {
    auto *d = static_cast<volatile uint8_t *>(dst);
    const auto *s = static_cast<const uint8_t *>(src);
    for (size_t i = 0u; i < n; ++i) d[i] = s[i];
}

HRESULT rpc_check(uint32_t op, const p_d3d8_wire_check_req_t &req) noexcept {
    p_d3d8_wire_status_rep_t rep{};
    if (!rpc_call(op, req, rep)) return D3DERR_NOTAVAILABLE;
    return to_hresult(rep.status);
}

} // namespace

D3D8Object::D3D8Object(uint32_t sdk_version) noexcept : sdk_version_(sdk_version) {}

HRESULT STDMETHODCALLTYPE D3D8Object::RegisterSoftwareDevice(void *init_fn) {
    return init_fn ? D3D_OK : D3DERR_INVALIDCALL;
}

UINT STDMETHODCALLTYPE D3D8Object::GetAdapterCount() {
    p_d3d8_wire_ping_req_t req{sdk_version_, 0xD3D80001u};
    p_d3d8_wire_ping_rep_t rep;
    (void)rpc_call(P_D3D8_OP_PING, req, rep);
    return 1u;
}

HRESULT STDMETHODCALLTYPE D3D8Object::GetAdapterIdentifier(UINT adapter, DWORD,
                                                           D3DADAPTER_IDENTIFIER8 *out_id) {
    if (adapter != D3DADAPTER_DEFAULT || !out_id) return D3DERR_INVALIDCALL;
    p_d3d8_wire_mode_req_t req{adapter, 0u};
    p_d3d8_wire_adapter_id_rep_t rep;
    if (!rpc_call(P_D3D8_OP_GET_ADAPTER_ID, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    bs_wine_patron_zero(out_id, sizeof(*out_id));
    copy_bytes(out_id->Driver, rep.driver, sizeof(rep.driver));
    copy_bytes(out_id->Description, rep.description, sizeof(rep.description));
    out_id->DriverVersion.QuadPart = static_cast<LONGLONG>(rep.driver_version);
    out_id->VendorId = rep.vendor_id;
    out_id->DeviceId = rep.device_id;
    out_id->SubSysId = rep.subsys_id;
    out_id->Revision = rep.revision;
    copy_bytes(&out_id->DeviceIdentifier, rep.dev_guid, sizeof(rep.dev_guid));
    out_id->WHQLLevel = rep.whql_level;
    return D3D_OK;
}

UINT STDMETHODCALLTYPE D3D8Object::GetAdapterModeCount(UINT adapter) {
    if (adapter != D3DADAPTER_DEFAULT) return 0u;
    p_d3d8_wire_mode_req_t req{adapter, 0u};
    p_d3d8_wire_status_rep_t rep{};
    return rpc_call(P_D3D8_OP_GET_MODE_COUNT, req, rep) ? rep.value : 0u;
}

HRESULT STDMETHODCALLTYPE D3D8Object::EnumAdapterModes(UINT adapter, UINT mode,
                                                       D3DDISPLAYMODE *out_mode) {
    if (adapter != D3DADAPTER_DEFAULT || !out_mode) return D3DERR_INVALIDCALL;
    p_d3d8_wire_mode_req_t req{adapter, mode};
    p_d3d8_wire_mode_rep_t rep;
    if (!rpc_call(P_D3D8_OP_ENUM_MODE, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    out_mode->Width = rep.mode.width;
    out_mode->Height = rep.mode.height;
    out_mode->RefreshRate = rep.mode.refresh_hz;
    out_mode->Format = static_cast<D3DFORMAT>(rep.mode.format);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D8Object::GetAdapterDisplayMode(UINT adapter,
                                                            D3DDISPLAYMODE *out_mode) {
    if (adapter != D3DADAPTER_DEFAULT || !out_mode) return D3DERR_INVALIDCALL;
    p_d3d8_wire_mode_req_t req{adapter, 0u};
    p_d3d8_wire_mode_rep_t rep;
    if (!rpc_call(P_D3D8_OP_GET_CUR_MODE, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    out_mode->Width = rep.mode.width;
    out_mode->Height = rep.mode.height;
    out_mode->RefreshRate = rep.mode.refresh_hz;
    out_mode->Format = static_cast<D3DFORMAT>(rep.mode.format);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D8Object::CheckDeviceType(UINT adapter, D3DDEVTYPE dev_type,
                                                      D3DFORMAT disp_fmt, D3DFORMAT bb_fmt,
                                                      BOOL windowed) {
    p_d3d8_wire_check_req_t req{adapter, static_cast<uint32_t>(dev_type),
                                static_cast<uint32_t>(disp_fmt), static_cast<uint32_t>(bb_fmt),
                                0u, 0u, windowed ? 1u : 0u, 0u};
    return rpc_check(P_D3D8_OP_CHECK_DEV_TYPE, req);
}

HRESULT STDMETHODCALLTYPE D3D8Object::CheckDeviceFormat(UINT adapter, D3DDEVTYPE dev_type,
                                                        D3DFORMAT adapter_fmt, DWORD usage,
                                                        D3DRESOURCETYPE rtype,
                                                        D3DFORMAT check_fmt) {
    p_d3d8_wire_check_req_t req{adapter, static_cast<uint32_t>(dev_type),
                                static_cast<uint32_t>(adapter_fmt), static_cast<uint32_t>(check_fmt),
                                usage, static_cast<uint32_t>(rtype), 0u, 0u};
    return rpc_check(P_D3D8_OP_CHECK_DEV_FMT, req);
}

HRESULT STDMETHODCALLTYPE D3D8Object::CheckDeviceMultiSampleType(UINT adapter, D3DDEVTYPE dev_type,
                                                                 D3DFORMAT surf_fmt, BOOL windowed,
                                                                 D3DMULTISAMPLE_TYPE samples) {
    p_d3d8_wire_check_req_t req{adapter, static_cast<uint32_t>(dev_type),
                                static_cast<uint32_t>(surf_fmt), 0u, 0u, 0u,
                                windowed ? 1u : 0u, static_cast<uint32_t>(samples)};
    return rpc_check(P_D3D8_OP_CHECK_MULTISAMPLE, req);
}

HRESULT STDMETHODCALLTYPE D3D8Object::CheckDepthStencilMatch(UINT adapter, D3DDEVTYPE dev_type,
                                                             D3DFORMAT adapter_fmt,
                                                             D3DFORMAT rt_fmt, D3DFORMAT ds_fmt) {
    p_d3d8_wire_check_req_t req{adapter, static_cast<uint32_t>(dev_type),
                                static_cast<uint32_t>(adapter_fmt), static_cast<uint32_t>(rt_fmt),
                                static_cast<uint32_t>(ds_fmt), 0u, 0u, 0u};
    return rpc_check(P_D3D8_OP_CHECK_DEPTH_MATCH, req);
}

HRESULT STDMETHODCALLTYPE D3D8Object::GetDeviceCaps(UINT adapter, D3DDEVTYPE dev_type,
                                                    D3DCAPS8 *out_caps) {
    if (!out_caps) return D3DERR_INVALIDCALL;
    p_d3d8_wire_caps_req_t req{sdk_version_, adapter, static_cast<uint32_t>(dev_type), 0u};
    p_d3d8_wire_caps_rep_t rep;
    if (!rpc_call(P_D3D8_OP_GET_CAPS, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    caps_from_wire(rep, *out_caps);
    return D3D_OK;
}

HMONITOR STDMETHODCALLTYPE D3D8Object::GetAdapterMonitor(UINT adapter) {
    return (adapter == D3DADAPTER_DEFAULT) ? reinterpret_cast<HMONITOR>(static_cast<uintptr_t>(1u))
                                           : nullptr;
}

HRESULT STDMETHODCALLTYPE D3D8Object::CreateDevice(UINT adapter, D3DDEVTYPE dev_type,
                                                   HWND focus_wnd, DWORD behavior_flags,
                                                   D3DPRESENT_PARAMETERS *pp,
                                                   IDirect3DDevice8 **out_dev) {
    if (out_dev) *out_dev = nullptr;
    if (!pp || !out_dev) return D3DERR_INVALIDCALL;
    p_d3d8_wire_dev_create_req_t req{sdk_version_, adapter, static_cast<uint32_t>(dev_type),
                                     behavior_flags, {}};
    pp_to_wire(*pp, focus_wnd, req.pp);
    p_d3d8_wire_dev_rep_t rep;
    if (!rpc_call(P_D3D8_OP_DEV_CREATE, req, rep)) return D3DERR_NOTAVAILABLE;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    pp_from_wire(rep.resolved_pp, *pp);
    DeviceInit init{this, sdk_version_, adapter, dev_type, focus_wnd, behavior_flags,
                    rep.dev_h, rep.sc_h, rep.bb_h, rep.ds_h, *pp};
    DeviceObject *dev = create_com<DeviceObject>(init);
    if (!dev) return E_OUTOFMEMORY;
    *out_dev = dev;
    return D3D_OK;
}

IDirect3D8 *create_d3d8(uint32_t sdk_version) noexcept {
    return create_com<D3D8Object>(sdk_version);
}

} // namespace d3d8::pe
