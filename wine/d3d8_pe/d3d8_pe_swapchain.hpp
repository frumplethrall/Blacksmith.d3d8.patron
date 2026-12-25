/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_swapchain.hpp
 * Freestanding C++20 IDirect3DSwapChain8 COM shell with RAII DisplayHook.
 */
#ifndef D3D8_PE_SWAPCHAIN_HPP
#define D3D8_PE_SWAPCHAIN_HPP

#include "d3d8_pe_bridge.hpp"
#include "d3d8_pe_com.hpp"

#include <cstdint>

namespace d3d8::pe {

struct SwapChainInit {
    IDirect3DDevice8       *dev;
    uint32_t                dev_h;
    uint32_t                sc_h;
    uint32_t                bb_h;
    D3DPRESENT_PARAMETERS   pp;
    HWND                    focus_wnd;
};

class SwapChainObject final : public ComObject<IDirect3DSwapChain8, SwapChainObject> {
public:
    static inline constexpr const GUID &kIid = kIidD3DSwapChain8;

    explicit SwapChainObject(const SwapChainInit &init) noexcept;
    ~SwapChainObject() noexcept;

    HRESULT STDMETHODCALLTYPE Present(const RECT *src, const RECT *dst, HWND override_wnd,
                                      const RGNDATA *dirty) override;
    HRESULT STDMETHODCALLTYPE GetBackBuffer(UINT idx, D3DBACKBUFFER_TYPE type,
                                            IDirect3DSurface8 **out_surf) override;

    uint32_t handle() const noexcept { return sc_h_; }

private:
    IDirect3DDevice8     *dev_;
    uint32_t              dev_h_;
    uint32_t              sc_h_;
    uint32_t              bb_h_;
    D3DPRESENT_PARAMETERS pp_;
    DisplayHook           display_;
};

} // namespace d3d8::pe

#endif /* D3D8_PE_SWAPCHAIN_HPP */
