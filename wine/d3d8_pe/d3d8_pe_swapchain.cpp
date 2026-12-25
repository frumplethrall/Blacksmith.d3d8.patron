/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_swapchain.cpp
 * Freestanding C++20 IDirect3DSwapChain8 COM shell over Guest RPC + DisplayHook.
 */
#include "d3d8_pe_swapchain.hpp"
#include "d3d8_pe_conv.hpp"
#include "d3d8_pe_surface.hpp"

namespace d3d8::pe {

SwapChainObject::SwapChainObject(const SwapChainInit &init) noexcept
    : dev_(init.dev), dev_h_(init.dev_h), sc_h_(init.sc_h), bb_h_(init.bb_h), pp_(init.pp) {
    if (dev_) dev_->AddRef();
    HWND wnd = pp_.hDeviceWindow ? pp_.hDeviceWindow : init.focus_wnd;
    uint32_t no_vsync =
        (pp_.FullScreen_PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE) ? 1u : 0u;
    bs_wpb_display_desc_t dd{wnd, pp_.BackBufferWidth, pp_.BackBufferHeight, no_vsync, 0u,
                             "Blacksmith Direct3D 8"};
    display_.attach(dd);
}

SwapChainObject::~SwapChainObject() noexcept {
    display_.detach();
    if (dev_h_ != 0u && sc_h_ != 0u) {
        p_d3d8_wire_handle_req_t req{dev_h_, sc_h_};
        p_d3d8_wire_status_rep_t rep{};
        rpc_call(P_D3D8_OP_SWAPCHAIN_DESTROY, req, rep);
    }
    if (dev_) dev_->Release();
}

HRESULT STDMETHODCALLTYPE SwapChainObject::Present(const RECT *src, const RECT *dst,
                                                   HWND override_wnd, const RGNDATA *) {
    p_d3d8_wire_present_req_t req;
    p_d3d8_wire_status_rep_t rep{};
    present_to_wire(dev_h_, sc_h_, src, dst, override_wnd, req);
    if (!rpc_call(P_D3D8_OP_SWAPCHAIN_PRESENT, req, rep)) return D3DERR_DEVICELOST;
    display_.present(override_wnd);
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE SwapChainObject::GetBackBuffer(UINT idx, D3DBACKBUFFER_TYPE type,
                                                         IDirect3DSurface8 **out_surf) {
    if (!out_surf) return D3DERR_INVALIDCALL;
    *out_surf = nullptr;
    if (type != D3DBACKBUFFER_TYPE_MONO || idx >= pp_.BackBufferCount) {
        return D3DERR_INVALIDCALL;
    }
    D3DSURFACE_DESC desc{};
    desc.Format = pp_.BackBufferFormat;
    desc.Type = D3DRTYPE_SURFACE;
    desc.Usage = D3DUSAGE_RENDERTARGET;
    desc.Pool = D3DPOOL_DEFAULT;
    desc.MultiSampleType = pp_.MultiSampleType;
    desc.Width = pp_.BackBufferWidth;
    desc.Height = pp_.BackBufferHeight;
    bool lk = (pp_.Flags & D3DPRESENTFLAG_LOCKABLE_BACKBUFFER) != 0u;
    SurfaceInit init{dev_, static_cast<IDirect3DSwapChain8 *>(this), bb_h_, desc, dev_h_, 0u, 0u, false, lk};
    SurfaceObject *surf = create_com<SurfaceObject>(init);
    if (!surf) return E_OUTOFMEMORY;
    *out_surf = surf;
    return D3D_OK;
}

} // namespace d3d8::pe
