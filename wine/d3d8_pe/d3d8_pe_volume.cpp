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

} // namespace d3d8::pe
