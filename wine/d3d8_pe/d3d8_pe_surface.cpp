/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_surface.cpp
 * Freestanding C++20 IDirect3DSurface8 COM shell implementation.
 */
#include "d3d8_pe_surface.hpp"

namespace d3d8::pe {

SurfaceObject::SurfaceObject(const SurfaceInit &i) noexcept
    : dev_(i.dev), container_(i.container), handle_(i.handle), dev_h_(i.dev_h), mip_(i.mip),
      slice_(i.slice), desc_(i.desc), owns_tex_(i.owns_tex), lockable_(i.lockable),
      locked_(false), shadow_(nullptr), shadow_cap_(0u), shadow_bytes_(0u), row_pitch_(0u),
      lock_off_(0u), lock_flags_(0u), lock_rect_{0, 0, 0, 0}, priv_() {
    if (dev_) dev_->AddRef();
    if (container_) container_->AddRef();
}

SurfaceObject::~SurfaceObject() noexcept {
    priv_.clear();
    if (shadow_) bs_wine_patron_free(shadow_);
    if (owns_tex_ && dev_h_ != 0u && handle_ != 0u) pe_destroy_tex_rpc(dev_h_, handle_);
    if (container_) container_->Release();
    if (dev_) dev_->Release();
}

HRESULT STDMETHODCALLTYPE SurfaceObject::GetDevice(IDirect3DDevice8 **out_dev) {
    if (!out_dev) return D3DERR_INVALIDCALL;
    *out_dev = dev_;
    if (dev_) dev_->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE SurfaceObject::SetPrivateData(REFGUID g, const void *d,
                                                        DWORD s, DWORD f) {
    return priv_.set(g, d, s, f);
}

HRESULT STDMETHODCALLTYPE SurfaceObject::GetPrivateData(REFGUID g, void *d, DWORD *s) {
    return priv_.get(g, d, s);
}

HRESULT STDMETHODCALLTYPE SurfaceObject::FreePrivateData(REFGUID g) {
    return priv_.erase(g);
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

HRESULT STDMETHODCALLTYPE SurfaceObject::LockRect(D3DLOCKED_RECT *locked, const RECT *rect,
                                                  DWORD flags) {
    const bool is_rt = (desc_.Usage & D3DUSAGE_RENDERTARGET) != 0u;
    const bool ro_rt = is_rt && ((flags & D3DLOCK_READONLY) != 0u);
    if (!locked || locked_ || (!lockable_ && !ro_rt && desc_.Pool == D3DPOOL_DEFAULT)) {
        return D3DERR_INVALIDCALL;
    }
    RECT r{0, 0, static_cast<LONG>(desc_.Width), static_cast<LONG>(desc_.Height)};
    if (rect) {
        if (rect->left < 0 || rect->top < 0 || rect->right <= rect->left ||
            rect->bottom <= rect->top || static_cast<uint32_t>(rect->right) > desc_.Width ||
            static_cast<uint32_t>(rect->bottom) > desc_.Height) {
            return D3DERR_INVALIDCALL;
        }
        r = *rect;
    }
    const bool tiny_ro = (desc_.Pool == D3DPOOL_DEFAULT) && ro_rt && r.left == 0 && r.top == 0;
    const uint32_t pitch_w = tiny_ro ? static_cast<uint32_t>(r.right) : desc_.Width;
    const uint32_t alloc_h = tiny_ro ? static_cast<uint32_t>(r.bottom) : desc_.Height;
    row_pitch_ = pe_calc_row_pitch(desc_.Format, pitch_w);
    shadow_bytes_ = pe_calc_surface_bytes(desc_.Format, pitch_w, alloc_h);
    const uint32_t need = shadow_bytes_ ? shadow_bytes_ : 1u;
    if (!shadow_ || shadow_cap_ < need) {
        auto *buf = static_cast<uint8_t *>(bs_wine_patron_calloc(1u, need));
        if (!buf) return E_OUTOFMEMORY;
        if (shadow_) bs_wine_patron_free(shadow_);
        shadow_ = buf;
        shadow_cap_ = need;
    }
    if (desc_.Pool == D3DPOOL_DEFAULT && is_rt && (flags & D3DLOCK_DISCARD) == 0u && dev_h_ != 0u) {
        p_d3d8_wire_readback_req_t rb;
        rb.dst_ptr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(shadow_));
        rb.dev_h = dev_h_;
        rb.width = static_cast<uint32_t>(r.right);
        rb.height = static_cast<uint32_t>(r.bottom);
        rb.row_pitch = row_pitch_;
        rb.byte_size = shadow_bytes_;
        rb.flags = handle_;
        p_d3d8_wire_status_rep_t rep{0, 0u};
        if (!rpc_call_ptr(P_D3D8_OP_READBACK_RT, rb, rep, BS_WPB_PTR_MASK_OUT(0u)) ||
            rep.status != P_D3D8_OK) {
            return D3DERR_INVALIDCALL;
        }
    }
    uint32_t y_off = r.top ? pe_calc_surface_bytes(desc_.Format, pitch_w, static_cast<uint32_t>(r.top)) : 0u;
    uint32_t x_off = pe_calc_row_pitch(desc_.Format, static_cast<uint32_t>(r.left));
    lock_off_ = y_off + x_off;
    lock_rect_ = r;
    lock_flags_ = flags;
    locked_ = true;
    locked->Pitch = static_cast<INT>(row_pitch_);
    locked->pBits = shadow_ + lock_off_;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE SurfaceObject::UnlockRect() {
    if (!locked_) return D3DERR_INVALIDCALL;
    locked_ = false;
    if ((lock_flags_ & D3DLOCK_READONLY) != 0u || dev_h_ == 0u || handle_ == 0u) return D3D_OK;
    p_d3d8_wire_tex_upload_req_t req;
    req.data_ptr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(shadow_ + lock_off_));
    req.dev_h = dev_h_;
    req.tex_h = handle_;
    req.mip = mip_;
    req.slice = slice_;
    req.x = static_cast<uint32_t>(lock_rect_.left);
    req.y = static_cast<uint32_t>(lock_rect_.top);
    req.width = static_cast<uint32_t>(lock_rect_.right - lock_rect_.left);
    req.height = static_cast<uint32_t>(lock_rect_.bottom - lock_rect_.top);
    req.row_pitch = row_pitch_;
    req.byte_size = (shadow_bytes_ > lock_off_) ? (shadow_bytes_ - lock_off_) : 0u;
    req.flags = static_cast<uint32_t>(lock_flags_);
    req.reserved = 0u;
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call_ptr(P_D3D8_OP_TEX_UPLOAD, req, rep, BS_WPB_PTR_MASK_IN(0u))) {
        return D3DERR_INVALIDCALL;
    }
    return to_hresult(rep.status);
}

} // namespace d3d8::pe
