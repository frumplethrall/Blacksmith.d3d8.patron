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
      bb_h_(init.bb_h), ds_h_(init.ds_h), cur_rt_h_(0u), cur_rt_mip_(0u), cur_rt_slice_(0u),
      cur_ds_h_(0u), ds_overridden_(false), cur_rt_desc_{}, cur_ds_desc_{},
      pp_(init.pp), cursor_visible_(FALSE), sh_head_(nullptr),
      bound_ib_(nullptr), bound_base_vtx_(0u), clip_status_{0u, 0xFFFFFFFFu},
      recording_sb_(false) {
    for (uint32_t i = 0u; i < 8u; ++i) {
        bound_tex_[i] = nullptr;
        bound_vb_[i] = nullptr;
        bound_vb_stride_[i] = 0u;
    }
    if (d3d_) d3d_->AddRef();
    HWND wnd = pp_.hDeviceWindow ? pp_.hDeviceWindow : focus_wnd_;
    uint32_t no_vsync =
        (pp_.FullScreen_PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE) ? 1u : 0u;
    bs_wpb_display_desc_t dd{wnd, pp_.BackBufferWidth, pp_.BackBufferHeight, no_vsync, 0u,
                             "Blacksmith Direct3D 8"};
    display_.attach(dd);
}

void DeviceObject::release_bound_refs() noexcept {
    for (uint32_t i = 0u; i < 8u; ++i) {
        if (bound_tex_[i]) {
            bound_tex_[i]->Release();
            bound_tex_[i] = nullptr;
        }
        if (bound_vb_[i]) {
            bound_vb_[i]->Release();
            bound_vb_[i] = nullptr;
        }
        bound_vb_stride_[i] = 0u;
    }
    if (bound_ib_) {
        bound_ib_->Release();
        bound_ib_ = nullptr;
    }
    bound_base_vtx_ = 0u;
}

DeviceObject::~DeviceObject() noexcept {
    release_bound_refs();
    free_shader_cache();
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
    p_d3d8_wire_caps_rep_t rep;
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

HRESULT STDMETHODCALLTYPE DeviceObject::CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS *pp,
                                                                  IDirect3DSwapChain8 **out_sc) {
    if (!pp || !out_sc) return D3DERR_INVALIDCALL;
    *out_sc = nullptr;
    p_d3d8_wire_dev_reset_req_t req{dev_h_, 0u, {}};
    pp_to_wire(*pp, focus_wnd_, req.pp);
    p_d3d8_wire_dev_rep_t rep{};
    if (!rpc_call(P_D3D8_OP_SWAPCHAIN_CREATE, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    pp_from_wire(rep.resolved_pp, *pp);
    SwapChainInit init{this, dev_h_, rep.sc_h, rep.bb_h, *pp, focus_wnd_};
    SwapChainObject *sc = create_com<SwapChainObject>(init);
    if (!sc) return E_OUTOFMEMORY;
    *out_sc = sc;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::Reset(D3DPRESENT_PARAMETERS *pp) {
    if (!pp) return D3DERR_INVALIDCALL;
    p_d3d8_wire_dev_reset_req_t req{dev_h_, 0u, {}};
    pp_to_wire(*pp, focus_wnd_, req.pp);
    p_d3d8_wire_dev_rep_t rep{};
    if (!rpc_call(P_D3D8_OP_DEV_RESET, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    pp_from_wire(rep.resolved_pp, *pp);
    pp_ = *pp;
    sc_h_ = rep.sc_h;
    bb_h_ = rep.bb_h;
    ds_h_ = rep.ds_h;
    release_bound_refs();
    recording_sb_ = false;
    cur_rt_h_ = 0u;
    cur_ds_h_ = 0u;
    ds_overridden_ = false;
    HWND wnd = pp_.hDeviceWindow ? pp_.hDeviceWindow : focus_wnd_;
    uint32_t no_vsync =
        (pp_.FullScreen_PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE) ? 1u : 0u;
    display_.resize(wnd, pp_.BackBufferWidth, pp_.BackBufferHeight, no_vsync);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::Present(const RECT *src, const RECT *dst,
                                                HWND override_wnd, const RGNDATA *) {
    p_d3d8_wire_present_req_t req;
    p_d3d8_wire_status_rep_t rep{};
    present_to_wire(dev_h_, 0u, src, dst, override_wnd, req);
    if (!rpc_call(P_D3D8_OP_DEV_PRESENT, req, rep)) return D3DERR_DEVICELOST;
    display_.present(override_wnd);
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetBackBuffer(UINT idx, D3DBACKBUFFER_TYPE type,
                                                      IDirect3DSurface8 **out_surf) {
    if (!out_surf) return D3DERR_INVALIDCALL;
    *out_surf = nullptr;
    if (type != D3DBACKBUFFER_TYPE_MONO || idx >= pp_.BackBufferCount) return D3DERR_INVALIDCALL;
    D3DSURFACE_DESC desc{};
    desc.Format = pp_.BackBufferFormat;
    desc.Type = D3DRTYPE_SURFACE;
    desc.Usage = D3DUSAGE_RENDERTARGET;
    desc.Pool = D3DPOOL_DEFAULT;
    desc.MultiSampleType = pp_.MultiSampleType;
    desc.Width = pp_.BackBufferWidth;
    desc.Height = pp_.BackBufferHeight;
    bool lk = (pp_.Flags & D3DPRESENTFLAG_LOCKABLE_BACKBUFFER) != 0u;
    SurfaceInit init{this, nullptr, bb_h_, desc, dev_h_, 0u, 0u, false, lk};
    SurfaceObject *surf = create_com<SurfaceObject>(init);
    if (!surf) return E_OUTOFMEMORY;
    *out_surf = surf;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetRasterStatus(D3DRASTER_STATUS *st) {
    if (!st) return D3DERR_INVALIDCALL;
    st->InVBlank = FALSE;
    st->ScanLine = 0u;
    return D3D_OK;
}

void STDMETHODCALLTYPE DeviceObject::SetGammaRamp(DWORD flags, const D3DGAMMARAMP *ramp) {
    if (!ramp) return;
    p_d3d8_wire_gamma_t req;
    req.dev_h = dev_h_;
    req.sc_h = 0u;
    req.flags = flags;
    req.reserved = 0u;
    for (uint32_t i = 0u; i < 256u; ++i) {
        req.red[i] = ramp->red[i];
        req.green[i] = ramp->green[i];
        req.blue[i] = ramp->blue[i];
    }
    p_d3d8_wire_status_rep_t rep{};
    rpc_call(P_D3D8_OP_DEV_SET_GAMMA, req, rep);
}

void STDMETHODCALLTYPE DeviceObject::GetGammaRamp(D3DGAMMARAMP *out_ramp) {
    if (!out_ramp) return;
    p_d3d8_wire_handle_req_t req{dev_h_, 0u};
    p_d3d8_wire_gamma_t rep;
    if (!rpc_call(P_D3D8_OP_DEV_GET_GAMMA, req, rep)) return;
    for (uint32_t i = 0u; i < 256u; ++i) {
        out_ramp->red[i] = rep.red[i];
        out_ramp->green[i] = rep.green[i];
        out_ramp->blue[i] = rep.blue[i];
    }
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetRenderTarget(IDirect3DSurface8 **out_rt) {
    if (!out_rt) return D3DERR_INVALIDCALL;
    if (cur_rt_h_ == 0u) return GetBackBuffer(0u, D3DBACKBUFFER_TYPE_MONO, out_rt);
    SurfaceInit init{this, nullptr, cur_rt_h_, cur_rt_desc_, dev_h_, cur_rt_mip_, cur_rt_slice_};
    auto *surf = create_com<SurfaceObject>(init);
    if (!surf) return E_OUTOFMEMORY;
    *out_rt = surf;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetDepthStencilSurface(IDirect3DSurface8 **out_ds) {
    if (!out_ds) return D3DERR_INVALIDCALL;
    *out_ds = nullptr;
    if (ds_overridden_) {
        if (cur_ds_h_ == 0u) return D3DERR_NOTFOUND;
        SurfaceInit init{this, nullptr, cur_ds_h_, cur_ds_desc_, dev_h_};
        auto *surf = create_com<SurfaceObject>(init);
        if (!surf) return E_OUTOFMEMORY;
        *out_ds = surf;
        return D3D_OK;
    }
    if (ds_h_ == 0u || !pp_.EnableAutoDepthStencil) return D3DERR_NOTFOUND;
    D3DSURFACE_DESC desc{};
    desc.Format = pp_.AutoDepthStencilFormat;
    desc.Type = D3DRTYPE_SURFACE;
    desc.Usage = D3DUSAGE_DEPTHSTENCIL;
    desc.Pool = D3DPOOL_DEFAULT;
    desc.MultiSampleType = pp_.MultiSampleType;
    desc.Width = pp_.BackBufferWidth;
    desc.Height = pp_.BackBufferHeight;
    SurfaceInit init{this, nullptr, ds_h_, desc, dev_h_};
    SurfaceObject *surf = create_com<SurfaceObject>(init);
    if (!surf) return E_OUTOFMEMORY;
    *out_ds = surf;
    return D3D_OK;
}

} // namespace d3d8::pe
