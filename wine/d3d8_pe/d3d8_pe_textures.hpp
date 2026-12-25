/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_textures.hpp
 * Freestanding C++20 BaseTextureObject, IDirect3DTexture8 & IDirect3DCubeTexture8 shells.
 */
#ifndef D3D8_PE_TEXTURES_HPP
#define D3D8_PE_TEXTURES_HPP

#include "d3d8_pe_resource_base.hpp"
#include "d3d8_pe_surface.hpp"
#include <cstdint>

namespace d3d8::pe {

struct TexInit {
    IDirect3DDevice8 *dev;
    uint32_t          dev_h, tex_h, width, height, depth, levels;
    DWORD             usage;
    D3DFORMAT         format;
    D3DPOOL           pool;
};

struct TexLockSlot;
template <typename Iface, typename Derived>
class BaseTextureObject : public ResourceObject<Iface, Derived> {
protected:
    BaseTextureObject() noexcept
        : ResourceObject<Iface, Derived>(), width_(0u), height_(0u), depth_(1u),
          levels_(1u), lod_(0u), usage_(0u), format_(D3DFMT_UNKNOWN), pool_(D3DPOOL_DEFAULT) {}
    ~BaseTextureObject() noexcept = default;
    void init_tex(const TexInit &i, D3DRESOURCETYPE type) noexcept {
        this->init_resource(i.dev, i.dev_h, i.tex_h, type);
        width_ = i.width;
        height_ = i.height;
        depth_ = i.depth ? i.depth : 1u;
        levels_ = i.levels ? i.levels : 1u;
        usage_ = i.usage;
        format_ = i.format;
        pool_ = i.pool;
    }
    void release_tex() noexcept {
        pe_destroy_tex_rpc(this->dev_h_, this->res_h_);
        this->release_resource();
    }

public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
        if (ppv && guid_eq(riid, kIidD3DBaseTexture8)) {
            *ppv = static_cast<IDirect3DBaseTexture8 *>(this);
            this->AddRef();
            return S_OK;
        }
        return ResourceObject<Iface, Derived>::QueryInterface(riid, ppv);
    }
    DWORD STDMETHODCALLTYPE SetLOD(DWORD l) override {
        DWORD prev = lod_;
        lod_ = (l < levels_) ? l : (levels_ - 1u);
        return prev;
    }
    DWORD STDMETHODCALLTYPE GetLOD() override { return lod_; }
    DWORD STDMETHODCALLTYPE GetLevelCount() override { return levels_; }
    uint32_t width() const noexcept { return width_; }
    uint32_t height() const noexcept { return height_; }
    uint32_t depth() const noexcept { return depth_; }
protected:
    uint32_t  width_, height_, depth_, levels_, lod_;
    DWORD     usage_;
    D3DFORMAT format_;
    D3DPOOL   pool_;
};
class Texture2DObject final : public BaseTextureObject<IDirect3DTexture8, Texture2DObject> {
public:
    static inline constexpr const GUID &kIid = kIidD3DTexture8;
    explicit Texture2DObject(const TexInit &i) noexcept;
    ~Texture2DObject() noexcept;
    HRESULT STDMETHODCALLTYPE GetLevelDesc(UINT lvl, D3DSURFACE_DESC *desc) override;
    HRESULT STDMETHODCALLTYPE GetSurfaceLevel(UINT lvl, IDirect3DSurface8 **out) override;
    HRESULT STDMETHODCALLTYPE LockRect(UINT lvl, D3DLOCKED_RECT *r, const RECT *rc, DWORD f) override;
    HRESULT STDMETHODCALLTYPE UnlockRect(UINT lvl) override;
    HRESULT STDMETHODCALLTYPE AddDirtyRect(const RECT *rc) override;
private:
    TexLockSlot *slots_;
};
class CubeTextureObject final : public BaseTextureObject<IDirect3DCubeTexture8, CubeTextureObject> {
public:
    static inline constexpr const GUID &kIid = kIidD3DCubeTexture8;
    explicit CubeTextureObject(const TexInit &i) noexcept;
    ~CubeTextureObject() noexcept;
    HRESULT STDMETHODCALLTYPE GetLevelDesc(UINT lvl, D3DSURFACE_DESC *desc) override;
    HRESULT STDMETHODCALLTYPE GetCubeMapSurface(D3DCUBEMAP_FACES f, UINT lvl, IDirect3DSurface8 **out) override;
    HRESULT STDMETHODCALLTYPE LockRect(D3DCUBEMAP_FACES f, UINT lvl, D3DLOCKED_RECT *r,
                                       const RECT *rc, DWORD fl) override;
    HRESULT STDMETHODCALLTYPE UnlockRect(D3DCUBEMAP_FACES f, UINT lvl) override;
    HRESULT STDMETHODCALLTYPE AddDirtyRect(D3DCUBEMAP_FACES f, const RECT *rc) override;
private:
    TexLockSlot *slots_;
};

} // namespace d3d8::pe
#endif /* D3D8_PE_TEXTURES_HPP */
