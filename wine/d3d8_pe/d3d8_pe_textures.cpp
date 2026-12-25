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

} // namespace d3d8::pe
