/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_d3d.hpp
 * Freestanding C++20 IDirect3D8 COM shell inheriting directly from <d3d8.h>.
 */
#ifndef D3D8_PE_D3D_HPP
#define D3D8_PE_D3D_HPP

#include "d3d8_pe_com.hpp"

#include <cstdint>

namespace d3d8::pe {

class D3D8Object final : public ComObject<IDirect3D8, D3D8Object> {
public:
    static inline constexpr const GUID &kIid = IID_IDirect3D8;

    explicit D3D8Object(uint32_t sdk_version) noexcept;
    ~D3D8Object() noexcept = default;

    HRESULT STDMETHODCALLTYPE RegisterSoftwareDevice(void *init_fn) override;
    UINT    STDMETHODCALLTYPE GetAdapterCount() override;
    HRESULT STDMETHODCALLTYPE GetAdapterIdentifier(UINT adapter, DWORD flags,
                                                   D3DADAPTER_IDENTIFIER8 *out_id) override;
    UINT    STDMETHODCALLTYPE GetAdapterModeCount(UINT adapter) override;
    HRESULT STDMETHODCALLTYPE EnumAdapterModes(UINT adapter, UINT mode,
                                               D3DDISPLAYMODE *out_mode) override;
    HRESULT STDMETHODCALLTYPE GetAdapterDisplayMode(UINT adapter,
                                                    D3DDISPLAYMODE *out_mode) override;
    HRESULT STDMETHODCALLTYPE CheckDeviceType(UINT adapter, D3DDEVTYPE dev_type,
                                              D3DFORMAT disp_fmt, D3DFORMAT bb_fmt,
                                              BOOL windowed) override;
    HRESULT STDMETHODCALLTYPE CheckDeviceFormat(UINT adapter, D3DDEVTYPE dev_type,
                                                D3DFORMAT adapter_fmt, DWORD usage,
                                                D3DRESOURCETYPE rtype,
                                                D3DFORMAT check_fmt) override;
    HRESULT STDMETHODCALLTYPE CheckDeviceMultiSampleType(UINT adapter, D3DDEVTYPE dev_type,
                                                         D3DFORMAT surf_fmt, BOOL windowed,
                                                         D3DMULTISAMPLE_TYPE samples) override;
    HRESULT STDMETHODCALLTYPE CheckDepthStencilMatch(UINT adapter, D3DDEVTYPE dev_type,
                                                     D3DFORMAT adapter_fmt, D3DFORMAT rt_fmt,
                                                     D3DFORMAT ds_fmt) override;
    HRESULT STDMETHODCALLTYPE GetDeviceCaps(UINT adapter, D3DDEVTYPE dev_type,
                                            D3DCAPS8 *out_caps) override;
    HMONITOR STDMETHODCALLTYPE GetAdapterMonitor(UINT adapter) override;
    HRESULT STDMETHODCALLTYPE CreateDevice(UINT adapter, D3DDEVTYPE dev_type, HWND focus_wnd,
                                           DWORD behavior_flags, D3DPRESENT_PARAMETERS *pp,
                                           IDirect3DDevice8 **out_dev) override;

    uint32_t sdk_version() const noexcept { return sdk_version_; }

private:
    uint32_t sdk_version_;
};

IDirect3D8 *create_d3d8(uint32_t sdk_version) noexcept;

} // namespace d3d8::pe

#endif /* D3D8_PE_D3D_HPP */
