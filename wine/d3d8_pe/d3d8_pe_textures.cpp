/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_textures.cpp
 * Freestanding C++20 IDirect3DTexture8 & IDirect3DCubeTexture8 shells.
 */
#include "d3d8_pe_textures.hpp"

namespace d3d8::pe {

struct TexLockSlot {
    uint8_t *shadow;
    uint32_t bytes, pitch, off;
    DWORD    flags;
    RECT     rect;
    bool     locked;
};

struct Lock2DInfo {
    D3DFORMAT fmt;
    DWORD     usage;
    D3DPOOL   pool;
    uint32_t  w, h;
};

HRESULT pe_tex_lock_2d(TexLockSlot &s, const Lock2DInfo &d, D3DLOCKED_RECT *out,
                       const RECT *rect, DWORD flags) noexcept {
    bool can_lock = (d.pool != D3DPOOL_DEFAULT) || ((d.usage & D3DUSAGE_DYNAMIC) != 0u);
    if (!out || s.locked || !can_lock) return D3DERR_INVALIDCALL;
    RECT r{0, 0, static_cast<LONG>(d.w), static_cast<LONG>(d.h)};
    if (rect) {
        if (rect->left < 0 || rect->top < 0 || rect->right <= rect->left ||
            rect->bottom <= rect->top || static_cast<uint32_t>(rect->right) > d.w ||
            static_cast<uint32_t>(rect->bottom) > d.h) return D3DERR_INVALIDCALL;
        r = *rect;
    }
    s.pitch = pe_calc_row_pitch(d.fmt, d.w);
    s.bytes = pe_calc_surface_bytes(d.fmt, d.w, d.h);
    if (!s.shadow) {
        s.shadow = static_cast<uint8_t *>(bs_wine_patron_calloc(1u, s.bytes ? s.bytes : 1u));
        if (!s.shadow) return E_OUTOFMEMORY;
    }
    uint32_t y_off = r.top ? pe_calc_surface_bytes(d.fmt, d.w, static_cast<uint32_t>(r.top)) : 0u;
    s.off = y_off + pe_calc_row_pitch(d.fmt, static_cast<uint32_t>(r.left));
    s.rect = r;
    s.flags = flags;
    s.locked = true;
    out->Pitch = static_cast<INT>(s.pitch);
    out->pBits = s.shadow + s.off;
    return D3D_OK;
}

HRESULT pe_tex_unlock_2d(TexLockSlot &s, uint32_t dev_h, uint32_t tex_h,
                         uint32_t mip, uint32_t slice) noexcept {
    if (!s.locked) return D3DERR_INVALIDCALL;
    s.locked = false;
    if ((s.flags & D3DLOCK_READONLY) != 0u) return D3D_OK;
    p_d3d8_wire_tex_upload_req_t req;
    req.data_ptr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(s.shadow + s.off));
    req.dev_h = dev_h;
    req.tex_h = tex_h;
    req.mip = mip;
    req.slice = slice;
    req.x = static_cast<uint32_t>(s.rect.left);
    req.y = static_cast<uint32_t>(s.rect.top);
    req.width = static_cast<uint32_t>(s.rect.right - s.rect.left);
    req.height = static_cast<uint32_t>(s.rect.bottom - s.rect.top);
    req.row_pitch = s.pitch;
    req.byte_size = (s.bytes > s.off) ? (s.bytes - s.off) : 0u;
    req.flags = static_cast<uint32_t>(s.flags);
    req.reserved = 0u;
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call_ptr(P_D3D8_OP_TEX_UPLOAD, req, rep, BS_WPB_PTR_MASK_IN(0u))) {
        return D3DERR_INVALIDCALL;
    }
    return to_hresult(rep.status);
}

void pe_free_tex_slots(TexLockSlot *slots, uint32_t count) noexcept {
    if (!slots) return;
    for (uint32_t i = 0u; i < count; ++i) {
        if (slots[i].shadow) bs_wine_patron_free(slots[i].shadow);
    }
    bs_wine_patron_free(slots);
}

D3DSURFACE_DESC pe_make_level_desc(D3DFORMAT fmt, DWORD usage, D3DPOOL pool,
                                   uint32_t w, uint32_t h) noexcept {
    D3DSURFACE_DESC d;
    d.Format = fmt;
    d.Type = D3DRTYPE_SURFACE;
    d.Usage = usage;
    d.Pool = pool;
    d.Size = pe_calc_surface_bytes(fmt, w, h);
    d.MultiSampleType = D3DMULTISAMPLE_NONE;
    d.Width = w;
    d.Height = h;
    return d;
}

Texture2DObject::Texture2DObject(const TexInit &i) noexcept : BaseTextureObject(), slots_(nullptr) {
    init_tex(i, D3DRTYPE_TEXTURE);
    slots_ = static_cast<TexLockSlot *>(bs_wine_patron_calloc(levels_, sizeof(TexLockSlot)));
}

Texture2DObject::~Texture2DObject() noexcept {
    pe_free_tex_slots(slots_, levels_);
    release_tex();
}

HRESULT STDMETHODCALLTYPE Texture2DObject::GetLevelDesc(UINT lvl, D3DSURFACE_DESC *desc) {
    if (!desc || lvl >= levels_) return D3DERR_INVALIDCALL;
    *desc = pe_make_level_desc(format_, usage_, pool_, pe_mip_dim(width_, lvl), pe_mip_dim(height_, lvl));
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE Texture2DObject::GetSurfaceLevel(UINT lvl, IDirect3DSurface8 **out) {
    if (!out || lvl >= levels_) return D3DERR_INVALIDCALL;
    D3DSURFACE_DESC d = pe_make_level_desc(format_, usage_, pool_, pe_mip_dim(width_, lvl), pe_mip_dim(height_, lvl));
    bool lk = (pool_ != D3DPOOL_DEFAULT) || ((usage_ & D3DUSAGE_DYNAMIC) != 0u);
    SurfaceInit si{dev_, static_cast<IDirect3DTexture8 *>(this), res_h_, d, dev_h_, lvl, 0u, false, lk};
    auto *surf = create_com<SurfaceObject>(si);
    if (!surf) return E_OUTOFMEMORY;
    *out = surf;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE Texture2DObject::LockRect(UINT lvl, D3DLOCKED_RECT *r,
                                                    const RECT *rc, DWORD flags) {
    if (!slots_ || lvl >= levels_) return D3DERR_INVALIDCALL;
    Lock2DInfo info{format_, usage_, pool_, pe_mip_dim(width_, lvl), pe_mip_dim(height_, lvl)};
    return pe_tex_lock_2d(slots_[lvl], info, r, rc, flags);
}

HRESULT STDMETHODCALLTYPE Texture2DObject::UnlockRect(UINT lvl) {
    if (!slots_ || lvl >= levels_) return D3DERR_INVALIDCALL;
    return pe_tex_unlock_2d(slots_[lvl], dev_h_, res_h_, lvl, 0u);
}

HRESULT STDMETHODCALLTYPE Texture2DObject::AddDirtyRect(const RECT *) { return D3D_OK; }

CubeTextureObject::CubeTextureObject(const TexInit &i) noexcept : BaseTextureObject(), slots_(nullptr) {
    init_tex(i, D3DRTYPE_CUBETEXTURE);
    slots_ = static_cast<TexLockSlot *>(bs_wine_patron_calloc(levels_ * 6u, sizeof(TexLockSlot)));
}

CubeTextureObject::~CubeTextureObject() noexcept {
    pe_free_tex_slots(slots_, levels_ * 6u);
    release_tex();
}

HRESULT STDMETHODCALLTYPE CubeTextureObject::GetLevelDesc(UINT lvl, D3DSURFACE_DESC *desc) {
    if (!desc || lvl >= levels_) return D3DERR_INVALIDCALL;
    uint32_t dim = pe_mip_dim(width_, lvl);
    *desc = pe_make_level_desc(format_, usage_, pool_, dim, dim);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE CubeTextureObject::GetCubeMapSurface(D3DCUBEMAP_FACES f, UINT lvl,
                                                               IDirect3DSurface8 **out) {
    uint32_t face = static_cast<uint32_t>(f);
    if (!out || face >= 6u || lvl >= levels_) return D3DERR_INVALIDCALL;
    uint32_t dim = pe_mip_dim(width_, lvl);
    D3DSURFACE_DESC d = pe_make_level_desc(format_, usage_, pool_, dim, dim);
    bool lk = (pool_ != D3DPOOL_DEFAULT) || ((usage_ & D3DUSAGE_DYNAMIC) != 0u);
    SurfaceInit si{dev_, static_cast<IDirect3DCubeTexture8 *>(this), res_h_, d, dev_h_, lvl, face, false, lk};
    auto *surf = create_com<SurfaceObject>(si);
    if (!surf) return E_OUTOFMEMORY;
    *out = surf;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE CubeTextureObject::LockRect(D3DCUBEMAP_FACES f, UINT lvl, D3DLOCKED_RECT *r,
                                                      const RECT *rc, DWORD flags) {
    uint32_t face = static_cast<uint32_t>(f);
    if (!slots_ || face >= 6u || lvl >= levels_) return D3DERR_INVALIDCALL;
    uint32_t dim = pe_mip_dim(width_, lvl);
    Lock2DInfo info{format_, usage_, pool_, dim, dim};
    return pe_tex_lock_2d(slots_[face * levels_ + lvl], info, r, rc, flags);
}

HRESULT STDMETHODCALLTYPE CubeTextureObject::UnlockRect(D3DCUBEMAP_FACES f, UINT lvl) {
    uint32_t face = static_cast<uint32_t>(f);
    if (!slots_ || face >= 6u || lvl >= levels_) return D3DERR_INVALIDCALL;
    return pe_tex_unlock_2d(slots_[face * levels_ + lvl], dev_h_, res_h_, lvl, face);
}

HRESULT STDMETHODCALLTYPE CubeTextureObject::AddDirtyRect(D3DCUBEMAP_FACES, const RECT *) {
    return D3D_OK;
}

} // namespace d3d8::pe
