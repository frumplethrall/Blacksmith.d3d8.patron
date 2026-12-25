/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_device.cpp
 * Freestanding C++20 IDirect3DDevice8 Kind 3 lifecycle, caps, swapchain, reset,
 * present, cursor, and gamma ramp implementation over Guest RPC + DisplayHook.
 */
#include "d3d8_pe_device.hpp"
#include "d3d8_pe_conv.hpp"
#include "d3d8_pe_surface.hpp"
#include "d3d8_pe_swapchain.hpp"

namespace d3d8::pe {

DeviceObject::DeviceObject(const DeviceInit &init) noexcept
    : d3d_(init.d3d), sdk_version_(init.sdk_version), adapter_(init.adapter),
      dev_type_(init.dev_type), focus_wnd_(init.focus_wnd),
      behavior_flags_(init.behavior_flags), dev_h_(init.dev_h), sc_h_(init.sc_h),
      bb_h_(init.bb_h), ds_h_(init.ds_h), pp_(init.pp), cursor_visible_(FALSE) {
    if (d3d_) d3d_->AddRef();
    HWND wnd = pp_.hDeviceWindow ? pp_.hDeviceWindow : focus_wnd_;
    uint32_t no_vsync =
        (pp_.FullScreen_PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE) ? 1u : 0u;
    bs_wpb_display_desc_t dd{wnd, pp_.BackBufferWidth, pp_.BackBufferHeight, no_vsync, 0u,
                             "Blacksmith Direct3D 8"};
    display_.attach(dd);
}

DeviceObject::~DeviceObject() noexcept {
    display_.detach();
    if (dev_h_ != 0u) {
        p_d3d8_wire_handle_req_t req{dev_h_, 0u};
        p_d3d8_wire_status_rep_t rep{};
        rpc_call(P_D3D8_OP_DEV_DESTROY, req, rep);
    }
    if (d3d_) d3d_->Release();
}

HRESULT STDMETHODCALLTYPE DeviceObject::TestCooperativeLevel() { return D3D_OK; }

UINT STDMETHODCALLTYPE DeviceObject::GetAvailableTextureMem() {
    p_d3d8_wire_ping_req_t req{sdk_version_, 0u};
    p_d3d8_wire_ping_rep_t rep{};
    if (!rpc_call(P_D3D8_OP_PING, req, rep) || rep.temper_gpu_bytes == 0ull) {
        return 512u * 1024u * 1024u;
    }
    uint64_t cap = rep.temper_gpu_bytes > 0x7FF00000ull ? 0x7FF00000ull : rep.temper_gpu_bytes;
    return static_cast<UINT>(cap & ~0xFFFFFu);
}

HRESULT STDMETHODCALLTYPE DeviceObject::ResourceManagerDiscardBytes(DWORD) { return D3D_OK; }

HRESULT STDMETHODCALLTYPE DeviceObject::GetDirect3D(IDirect3D8 **out_d3d) {
    if (!out_d3d) return D3DERR_INVALIDCALL;
    *out_d3d = d3d_;
    if (d3d_) d3d_->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetDeviceCaps(D3DCAPS8 *out_caps) {
    if (!out_caps) return D3DERR_INVALIDCALL;
    p_d3d8_wire_caps_req_t req{sdk_version_, adapter_, static_cast<uint32_t>(dev_type_), 0u};
    p_d3d8_wire_caps_rep_t rep{};
    if (!rpc_call(P_D3D8_OP_GET_CAPS, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    caps_from_wire(rep, *out_caps);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetDisplayMode(D3DDISPLAYMODE *out_mode) {
    if (!out_mode) return D3DERR_INVALIDCALL;
    p_d3d8_wire_mode_req_t req{adapter_, 0u};
    p_d3d8_wire_mode_rep_t rep{};
    if (!rpc_call(P_D3D8_OP_GET_CUR_MODE, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    out_mode->Width = rep.mode.width;
    out_mode->Height = rep.mode.height;
    out_mode->RefreshRate = rep.mode.refresh_hz;
    out_mode->Format = static_cast<D3DFORMAT>(rep.mode.format);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS *p) {
    if (!p) return D3DERR_INVALIDCALL;
    p->AdapterOrdinal = adapter_;
    p->DeviceType = dev_type_;
    p->hFocusWindow = focus_wnd_;
    p->BehaviorFlags = behavior_flags_;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetCursorProperties(UINT, UINT, IDirect3DSurface8 *bmp) {
    return bmp ? D3D_OK : D3DERR_INVALIDCALL;
}

void STDMETHODCALLTYPE DeviceObject::SetCursorPosition(UINT, UINT, DWORD) {}

WINBOOL STDMETHODCALLTYPE DeviceObject::ShowCursor(WINBOOL show) {
    WINBOOL prev = cursor_visible_;
    cursor_visible_ = show ? TRUE : FALSE;
    return prev;
}

} // namespace d3d8::pe
