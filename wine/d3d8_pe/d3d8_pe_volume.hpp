/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_volume.hpp
 * Freestanding C++20 IDirect3DVolume8 & IDirect3DVolumeTexture8 COM shells.
 */
#ifndef D3D8_PE_VOLUME_HPP
#define D3D8_PE_VOLUME_HPP

#include "d3d8_pe_textures.hpp"
#include <cstdint>

namespace d3d8::pe {

struct VolLockSlot;

struct VolumeInit {
    IDirect3DDevice8 *dev;
    IUnknown         *container;
    uint32_t          dev_h, tex_h, mip;
    D3DVOLUME_DESC    desc;
};

class VolumeObject final : public ComObject<IDirect3DVolume8, VolumeObject> {
public:
    static inline constexpr const GUID &kIid = kIidD3DVolume8;
    explicit VolumeObject(const VolumeInit &i) noexcept;
    ~VolumeObject() noexcept;

    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice8 **out_dev) override;
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID g, const void *d, DWORD s, DWORD f) override;
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID g, void *d, DWORD *s) override;
    HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID g) override;
    HRESULT STDMETHODCALLTYPE GetContainer(REFIID riid, void **out_cont) override;
    HRESULT STDMETHODCALLTYPE GetDesc(D3DVOLUME_DESC *out_desc) override;
    HRESULT STDMETHODCALLTYPE LockBox(D3DLOCKED_BOX *locked, const D3DBOX *box,
                                      DWORD flags) override;
    HRESULT STDMETHODCALLTYPE UnlockBox() override;

private:
    IDirect3DDevice8 *dev_;
    IUnknown         *container_;
    uint32_t          dev_h_, tex_h_, mip_;
    D3DVOLUME_DESC    desc_;
    VolLockSlot      *slot_;
    PrivateDataStore  priv_;
};

class VolumeTextureObject final
    : public BaseTextureObject<IDirect3DVolumeTexture8, VolumeTextureObject> {
public:
    static inline constexpr const GUID &kIid = kIidD3DVolumeTexture8;
    explicit VolumeTextureObject(const TexInit &i) noexcept;
    ~VolumeTextureObject() noexcept;

    HRESULT STDMETHODCALLTYPE GetLevelDesc(UINT lvl, D3DVOLUME_DESC *desc) override;
    HRESULT STDMETHODCALLTYPE GetVolumeLevel(UINT lvl, IDirect3DVolume8 **out) override;
    HRESULT STDMETHODCALLTYPE LockBox(UINT lvl, D3DLOCKED_BOX *locked, const D3DBOX *box,
                                      DWORD flags) override;
    HRESULT STDMETHODCALLTYPE UnlockBox(UINT lvl) override;
    HRESULT STDMETHODCALLTYPE AddDirtyBox(const D3DBOX *box) override;

private:
    VolLockSlot *slots_;
};

} // namespace d3d8::pe
#endif /* D3D8_PE_VOLUME_HPP */
