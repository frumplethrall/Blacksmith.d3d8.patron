/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_volume.cpp
 * Freestanding C++20 IDirect3DVolume8 & IDirect3DVolumeTexture8 COM shells.
 */
#include "d3d8_pe_volume.hpp"

namespace d3d8::pe {

struct VolLockSlot {
    uint8_t *shadow;
    uint32_t row_pitch, slice_pitch, total_bytes;
    DWORD    flags;
    D3DBOX   box;
    bool     locked;
};

HRESULT pe_vol_lock(VolLockSlot &s, const D3DVOLUME_DESC &d, D3DLOCKED_BOX *out,
                    const D3DBOX *box, DWORD flags) noexcept {
    bool can_lock = (d.Pool != D3DPOOL_DEFAULT) || ((d.Usage & D3DUSAGE_DYNAMIC) != 0u);
    if (!out || s.locked || !can_lock) return D3DERR_INVALIDCALL;
    D3DBOX b{0u, 0u, d.Width, d.Height, 0u, d.Depth};
    if (box) {
        if (box->Right <= box->Left || box->Bottom <= box->Top || box->Back <= box->Front ||
            box->Right > d.Width || box->Bottom > d.Height || box->Back > d.Depth) {
            return D3DERR_INVALIDCALL;
        }
        b = *box;
    }
    s.row_pitch = pe_calc_row_pitch(d.Format, d.Width);
    s.slice_pitch = pe_calc_surface_bytes(d.Format, d.Width, d.Height);
    s.total_bytes = s.slice_pitch * (d.Depth ? d.Depth : 1u);
    if (!s.shadow) {
        s.shadow = static_cast<uint8_t *>(bs_wine_patron_calloc(1u, s.total_bytes ? s.total_bytes : 1u));
        if (!s.shadow) return E_OUTOFMEMORY;
    }
    uint32_t y_off = b.Top ? pe_calc_surface_bytes(d.Format, d.Width, b.Top) : 0u;
    uint32_t off = b.Front * s.slice_pitch + y_off + pe_calc_row_pitch(d.Format, b.Left);
    s.box = b;
    s.flags = flags;
    s.locked = true;
    out->RowPitch = static_cast<INT>(s.row_pitch);
    out->SlicePitch = static_cast<INT>(s.slice_pitch);
    out->pBits = s.shadow + off;
    return D3D_OK;
}

HRESULT pe_vol_unlock(VolLockSlot &s, const D3DVOLUME_DESC &d, uint32_t dev_h,
                      uint32_t tex_h, uint32_t mip) noexcept {
    if (!s.locked) return D3DERR_INVALIDCALL;
    s.locked = false;
    if ((s.flags & D3DLOCK_READONLY) != 0u) return D3D_OK;
    uint32_t y_off = s.box.Top ? pe_calc_surface_bytes(d.Format, d.Width, s.box.Top) : 0u;
    uint32_t xy_off = y_off + pe_calc_row_pitch(d.Format, s.box.Left);
    for (uint32_t z = s.box.Front; z < s.box.Back; ++z) {
        uint32_t slice_off = z * s.slice_pitch + xy_off;
        p_d3d8_wire_tex_upload_req_t req;
        req.data_ptr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(s.shadow + slice_off));
        req.dev_h = dev_h;
        req.tex_h = tex_h;
        req.mip = mip;
        req.slice = z;
        req.x = s.box.Left;
        req.y = s.box.Top;
        req.width = s.box.Right - s.box.Left;
        req.height = s.box.Bottom - s.box.Top;
        req.row_pitch = s.row_pitch;
        req.byte_size = (s.slice_pitch > xy_off) ? (s.slice_pitch - xy_off) : 0u;
        req.flags = static_cast<uint32_t>(s.flags);
        req.reserved = 0u;
        p_d3d8_wire_status_rep_t rep{0, 0u};
        if (!rpc_call_ptr(P_D3D8_OP_TEX_UPLOAD, req, rep, BS_WPB_PTR_MASK_IN(0u))) {
            return D3DERR_INVALIDCALL;
        }
        if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    }
    return D3D_OK;
}

void pe_free_vol_slots(VolLockSlot *slots, uint32_t count) noexcept {
    if (!slots) return;
    for (uint32_t i = 0u; i < count; ++i) {
        if (slots[i].shadow) bs_wine_patron_free(slots[i].shadow);
    }
    bs_wine_patron_free(slots);
}

D3DVOLUME_DESC pe_make_vol_desc(D3DFORMAT fmt, DWORD usage, D3DPOOL pool,
                                uint32_t w, uint32_t h, uint32_t depth) noexcept {
    D3DVOLUME_DESC d;
    d.Format = fmt;
    d.Type = D3DRTYPE_VOLUME;
    d.Usage = usage;
    d.Pool = pool;
    d.Size = pe_calc_surface_bytes(fmt, w, h) * (depth ? depth : 1u);
    d.Width = w;
    d.Height = h;
    d.Depth = depth ? depth : 1u;
    return d;
}

VolumeObject::VolumeObject(const VolumeInit &i) noexcept
    : dev_(i.dev), container_(i.container), dev_h_(i.dev_h), tex_h_(i.tex_h), mip_(i.mip),
      desc_(i.desc), slot_(nullptr), priv_() {
    if (dev_) dev_->AddRef();
    if (container_) container_->AddRef();
    slot_ = static_cast<VolLockSlot *>(bs_wine_patron_calloc(1u, sizeof(VolLockSlot)));
}

VolumeObject::~VolumeObject() noexcept {
    priv_.clear();
    pe_free_vol_slots(slot_, 1u);
    if (container_) container_->Release();
    if (dev_) dev_->Release();
}

HRESULT STDMETHODCALLTYPE VolumeObject::GetDevice(IDirect3DDevice8 **out_dev) {
    if (!out_dev) return D3DERR_INVALIDCALL;
    *out_dev = dev_;
    if (dev_) dev_->AddRef();
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE VolumeObject::SetPrivateData(REFGUID g, const void *d, DWORD s, DWORD f) {
    return priv_.set(g, d, s, f);
}
HRESULT STDMETHODCALLTYPE VolumeObject::GetPrivateData(REFGUID g, void *d, DWORD *s) {
    return priv_.get(g, d, s);
}
HRESULT STDMETHODCALLTYPE VolumeObject::FreePrivateData(REFGUID g) { return priv_.erase(g); }

HRESULT STDMETHODCALLTYPE VolumeObject::GetContainer(REFIID riid, void **out_cont) {
    if (!out_cont) return D3DERR_INVALIDCALL;
    IUnknown *owner = container_ ? container_ : static_cast<IUnknown *>(dev_);
    return owner ? owner->QueryInterface(riid, out_cont) : E_NOINTERFACE;
}

HRESULT STDMETHODCALLTYPE VolumeObject::GetDesc(D3DVOLUME_DESC *out_desc) {
    if (!out_desc) return D3DERR_INVALIDCALL;
    *out_desc = desc_;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE VolumeObject::LockBox(D3DLOCKED_BOX *l, const D3DBOX *b, DWORD f) {
    return slot_ ? pe_vol_lock(*slot_, desc_, l, b, f) : E_OUTOFMEMORY;
}

HRESULT STDMETHODCALLTYPE VolumeObject::UnlockBox() {
    return slot_ ? pe_vol_unlock(*slot_, desc_, dev_h_, tex_h_, mip_) : D3DERR_INVALIDCALL;
}

VolumeTextureObject::VolumeTextureObject(const TexInit &i) noexcept
    : BaseTextureObject(), slots_(nullptr) {
    init_tex(i, D3DRTYPE_VOLUMETEXTURE);
    slots_ = static_cast<VolLockSlot *>(bs_wine_patron_calloc(levels_, sizeof(VolLockSlot)));
}

VolumeTextureObject::~VolumeTextureObject() noexcept {
    pe_free_vol_slots(slots_, levels_);
    release_tex();
}

HRESULT STDMETHODCALLTYPE VolumeTextureObject::GetLevelDesc(UINT lvl, D3DVOLUME_DESC *desc) {
    if (!desc || lvl >= levels_) return D3DERR_INVALIDCALL;
    *desc = pe_make_vol_desc(format_, usage_, pool_, pe_mip_dim(width_, lvl),
                             pe_mip_dim(height_, lvl), pe_mip_dim(depth_, lvl));
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE VolumeTextureObject::GetVolumeLevel(UINT lvl, IDirect3DVolume8 **out) {
    if (!out || lvl >= levels_) return D3DERR_INVALIDCALL;
    D3DVOLUME_DESC d = pe_make_vol_desc(format_, usage_, pool_, pe_mip_dim(width_, lvl),
                                        pe_mip_dim(height_, lvl), pe_mip_dim(depth_, lvl));
    VolumeInit vi{dev_, static_cast<IDirect3DVolumeTexture8 *>(this), dev_h_, res_h_, lvl, d};
    auto *vol = create_com<VolumeObject>(vi);
    if (!vol) return E_OUTOFMEMORY;
    *out = vol;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE VolumeTextureObject::LockBox(UINT lvl, D3DLOCKED_BOX *l,
                                                       const D3DBOX *b, DWORD f) {
    if (!slots_ || lvl >= levels_) return D3DERR_INVALIDCALL;
    D3DVOLUME_DESC d = pe_make_vol_desc(format_, usage_, pool_, pe_mip_dim(width_, lvl),
                                        pe_mip_dim(height_, lvl), pe_mip_dim(depth_, lvl));
    return pe_vol_lock(slots_[lvl], d, l, b, f);
}

HRESULT STDMETHODCALLTYPE VolumeTextureObject::UnlockBox(UINT lvl) {
    if (!slots_ || lvl >= levels_) return D3DERR_INVALIDCALL;
    D3DVOLUME_DESC d = pe_make_vol_desc(format_, usage_, pool_, pe_mip_dim(width_, lvl),
                                        pe_mip_dim(height_, lvl), pe_mip_dim(depth_, lvl));
    return pe_vol_unlock(slots_[lvl], d, dev_h_, res_h_, lvl);
}

HRESULT STDMETHODCALLTYPE VolumeTextureObject::AddDirtyBox(const D3DBOX *) { return D3D_OK; }

} // namespace d3d8::pe
