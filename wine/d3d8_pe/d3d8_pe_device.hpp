/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_device.hpp
 * Freestanding C++20 IDirect3DDevice8 COM shell (97-slot Microsoft i386 vtable).
 */
#ifndef D3D8_PE_DEVICE_HPP
#define D3D8_PE_DEVICE_HPP

#include "d3d8_pe_bridge.hpp"
#include "d3d8_pe_com.hpp"

#include <cstdint>

namespace d3d8::pe {

struct DeviceInit {
    IDirect3D8           *d3d;
    uint32_t              sdk_version;
    uint32_t              adapter;
    D3DDEVTYPE            dev_type;
    HWND                  focus_wnd;
    DWORD                 behavior_flags;
    uint32_t              dev_h;
    uint32_t              sc_h;
    uint32_t              bb_h;
    uint32_t              ds_h;
    D3DPRESENT_PARAMETERS pp;
};

class DeviceObject final : public ComObject<IDirect3DDevice8, DeviceObject> {
public:
    static inline constexpr const GUID &kIid = kIidD3DDevice8;

    explicit DeviceObject(const DeviceInit &init) noexcept;
    ~DeviceObject() noexcept;

    HRESULT STDMETHODCALLTYPE TestCooperativeLevel() override;
    UINT    STDMETHODCALLTYPE GetAvailableTextureMem() override;
    HRESULT STDMETHODCALLTYPE ResourceManagerDiscardBytes(DWORD bytes) override;
    HRESULT STDMETHODCALLTYPE GetDirect3D(IDirect3D8 **out_d3d) override;
    HRESULT STDMETHODCALLTYPE GetDeviceCaps(D3DCAPS8 *out_caps) override;
    HRESULT STDMETHODCALLTYPE GetDisplayMode(D3DDISPLAYMODE *out_mode) override;
    HRESULT STDMETHODCALLTYPE GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS *p) override;
    HRESULT STDMETHODCALLTYPE SetCursorProperties(UINT hx, UINT hy,
                                                  IDirect3DSurface8 *bmp) override;
    void    STDMETHODCALLTYPE SetCursorPosition(UINT x, UINT y, DWORD flags) override;
    WINBOOL STDMETHODCALLTYPE ShowCursor(WINBOOL show) override;
    HRESULT STDMETHODCALLTYPE CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS *pp,
                                                        IDirect3DSwapChain8 **out_sc) override;
    HRESULT STDMETHODCALLTYPE Reset(D3DPRESENT_PARAMETERS *pp) override;
    HRESULT STDMETHODCALLTYPE Present(const RECT *src, const RECT *dst, HWND override_wnd,
                                      const RGNDATA *dirty) override;
    HRESULT STDMETHODCALLTYPE GetBackBuffer(UINT idx, D3DBACKBUFFER_TYPE type,
                                            IDirect3DSurface8 **out_surf) override;
    HRESULT STDMETHODCALLTYPE GetRasterStatus(D3DRASTER_STATUS *out_status) override;
    void    STDMETHODCALLTYPE SetGammaRamp(DWORD flags, const D3DGAMMARAMP *ramp) override;
    void    STDMETHODCALLTYPE GetGammaRamp(D3DGAMMARAMP *out_ramp) override;
    HRESULT STDMETHODCALLTYPE GetRenderTarget(IDirect3DSurface8 **out_rt) override;
    HRESULT STDMETHODCALLTYPE GetDepthStencilSurface(IDirect3DSurface8 **out_ds) override;

private:
    IDirect3D8           *d3d_;
    uint32_t              sdk_version_;
    uint32_t              adapter_;
    D3DDEVTYPE            dev_type_;
    HWND                  focus_wnd_;
    DWORD                 behavior_flags_;
    uint32_t              dev_h_;
    uint32_t              sc_h_;
    uint32_t              bb_h_;
    uint32_t              ds_h_;
    D3DPRESENT_PARAMETERS pp_;
    WINBOOL               cursor_visible_;
    DisplayHook           display_;
};

} // namespace d3d8::pe

#endif /* D3D8_PE_DEVICE_HPP */
