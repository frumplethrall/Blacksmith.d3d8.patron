/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_surface.hpp
 * Freestanding C++20 IDirect3DSurface8 COM shell for backbuffers and depth surfaces.
 */
#ifndef D3D8_PE_SURFACE_HPP
#define D3D8_PE_SURFACE_HPP

#include "d3d8_pe_com.hpp"
#include "d3d8_pe_resource_base.hpp"

#include <cstdint>

namespace d3d8::pe {

struct SurfaceInit {
    IDirect3DDevice8 *dev;
    IUnknown         *container;
    uint32_t          handle;
    D3DSURFACE_DESC   desc;
    uint32_t          dev_h    = 0u;
    uint32_t          mip      = 0u;
    uint32_t          slice    = 0u;
    bool              owns_tex = false;
    bool              lockable = false;
};

class SurfaceObject final : public ComObject<IDirect3DSurface8, SurfaceObject> {
public:
    static inline constexpr const GUID &kIid = kIidD3DSurface8;

    explicit SurfaceObject(const SurfaceInit &init) noexcept;
    ~SurfaceObject() noexcept;

    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice8 **out_dev) override;
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID guid, const void *data,
                                             DWORD size, DWORD flags) override;
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID guid, void *data,
                                             DWORD *size) override;
    HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID guid) override;
    HRESULT STDMETHODCALLTYPE GetContainer(REFIID riid, void **out_cont) override;
    HRESULT STDMETHODCALLTYPE GetDesc(D3DSURFACE_DESC *out_desc) override;
    HRESULT STDMETHODCALLTYPE LockRect(D3DLOCKED_RECT *locked, const RECT *rect,
                                       DWORD flags) override;
    HRESULT STDMETHODCALLTYPE UnlockRect() override;

    uint32_t handle() const noexcept { return handle_; }
    uint32_t mip() const noexcept { return mip_; }
    uint32_t slice() const noexcept { return slice_; }
    const D3DSURFACE_DESC &desc() const noexcept { return desc_; }

private:
    IDirect3DDevice8 *dev_;
    IUnknown         *container_;
    uint32_t          handle_, dev_h_, mip_, slice_;
    D3DSURFACE_DESC   desc_;
    bool              owns_tex_, lockable_, locked_;
    uint8_t          *shadow_;
    uint32_t          shadow_cap_, shadow_bytes_, row_pitch_, lock_off_;
    DWORD             lock_flags_;
    RECT              lock_rect_;
    PrivateDataStore  priv_;
};

} // namespace d3d8::pe

#endif /* D3D8_PE_SURFACE_HPP */
