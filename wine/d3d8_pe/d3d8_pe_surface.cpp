/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_surface.cpp
 * Freestanding C++20 IDirect3DSurface8 COM shell implementation.
 */
#include "d3d8_pe_surface.hpp"

namespace d3d8::pe {

SurfaceObject::SurfaceObject(const SurfaceInit &init) noexcept
    : dev_(init.dev), container_(init.container), handle_(init.handle), desc_(init.desc) {
    if (dev_) dev_->AddRef();
    if (container_) container_->AddRef();
}

SurfaceObject::~SurfaceObject() noexcept {
    if (container_) container_->Release();
    if (dev_) dev_->Release();
}

HRESULT STDMETHODCALLTYPE SurfaceObject::GetDevice(IDirect3DDevice8 **out_dev) {
    if (!out_dev) return D3DERR_INVALIDCALL;
    *out_dev = dev_;
    if (dev_) dev_->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE SurfaceObject::SetPrivateData(REFGUID, const void *data,
                                                        DWORD, DWORD) {
    return data ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE SurfaceObject::GetPrivateData(REFGUID, void *, DWORD *size) {
    return size ? D3DERR_NOTFOUND : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE SurfaceObject::FreePrivateData(REFGUID) {
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE SurfaceObject::GetContainer(REFIID riid, void **out_cont) {
    if (!out_cont) return D3DERR_INVALIDCALL;
    IUnknown *owner = container_ ? container_ : static_cast<IUnknown *>(dev_);
    if (!owner) return E_NOINTERFACE;
    return owner->QueryInterface(riid, out_cont);
}

HRESULT STDMETHODCALLTYPE SurfaceObject::GetDesc(D3DSURFACE_DESC *out_desc) {
    if (!out_desc) return D3DERR_INVALIDCALL;
    *out_desc = desc_;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE SurfaceObject::LockRect(D3DLOCKED_RECT *locked, const RECT *, DWORD) {
    if (!locked) return D3DERR_INVALIDCALL;
    locked->Pitch = 0;
    locked->pBits = nullptr;
    return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE SurfaceObject::UnlockRect() {
    return D3DERR_INVALIDCALL;
}

} // namespace d3d8::pe
