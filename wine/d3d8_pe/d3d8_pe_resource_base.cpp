/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_resource_base.cpp
 * Freestanding PrivateDataStore, constexpr format metrics, and destroy RPC helpers.
 */
#include "d3d8_pe_resource_base.hpp"
#include <array>

namespace d3d8::pe {
namespace {

struct FmtMetric {
    uint32_t fmt;
    uint8_t  bytes;
    uint8_t  bc;
};

constexpr std::array<FmtMetric, 26> kMetrics = {{
    {P_D3D8_FMT_DXT1, 8u, 1u}, {P_D3D8_FMT_DXT2, 16u, 1u}, {P_D3D8_FMT_DXT3, 16u, 1u},
    {P_D3D8_FMT_DXT4, 16u, 1u}, {P_D3D8_FMT_DXT5, 16u, 1u}, {P_D3D8_FMT_R3G3B2, 1u, 0u},
    {P_D3D8_FMT_A8, 1u, 0u}, {P_D3D8_FMT_L8, 1u, 0u}, {P_D3D8_FMT_P8, 1u, 0u},
    {P_D3D8_FMT_A4L4, 1u, 0u}, {P_D3D8_FMT_R8G8B8, 3u, 0u}, {P_D3D8_FMT_R5G6B5, 2u, 0u},
    {P_D3D8_FMT_X1R5G5B5, 2u, 0u}, {P_D3D8_FMT_A1R5G5B5, 2u, 0u}, {P_D3D8_FMT_A4R4G4B4, 2u, 0u},
    {P_D3D8_FMT_A8R3G3B2, 2u, 0u}, {P_D3D8_FMT_X4R4G4B4, 2u, 0u}, {P_D3D8_FMT_A8P8, 2u, 0u},
    {P_D3D8_FMT_A8L8, 2u, 0u}, {P_D3D8_FMT_V8U8, 2u, 0u}, {P_D3D8_FMT_L6V5U5, 2u, 0u},
    {P_D3D8_FMT_UYVY, 2u, 0u}, {P_D3D8_FMT_YUY2, 2u, 0u}, {P_D3D8_FMT_D16, 2u, 0u},
    {P_D3D8_FMT_D16_LOCKABLE, 2u, 0u}, {P_D3D8_FMT_D15S1, 2u, 0u},
}};

FmtMetric get_metric(D3DFORMAT fmt) noexcept {
    uint32_t f = static_cast<uint32_t>(fmt);
    for (const auto &m : kMetrics) {
        if (m.fmt == f) return m;
    }
    return {f, 4u, 0u};
}

} // namespace

uint32_t pe_mip_dim(uint32_t base, uint32_t lvl) noexcept {
    uint32_t v = (lvl < 32u) ? (base >> lvl) : 1u;
    return v ? v : 1u;
}

uint32_t pe_calc_row_pitch(D3DFORMAT fmt, uint32_t width) noexcept {
    FmtMetric m = get_metric(fmt);
    return m.bc ? (((width + 3u) / 4u) * m.bytes) : (width * m.bytes);
}

uint32_t pe_calc_surface_bytes(D3DFORMAT fmt, uint32_t width, uint32_t height) noexcept {
    FmtMetric m = get_metric(fmt);
    uint32_t rows = m.bc ? ((height + 3u) / 4u) : height;
    return pe_calc_row_pitch(fmt, width) * (rows ? rows : 1u);
}

void pe_destroy_buf_rpc(uint32_t dev_h, uint32_t buf_h) noexcept {
    p_d3d8_wire_handle_req_t req{dev_h, buf_h};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    rpc_call(P_D3D8_OP_BUF_DESTROY, req, rep);
}

void pe_destroy_tex_rpc(uint32_t dev_h, uint32_t tex_h) noexcept {
    p_d3d8_wire_handle_req_t req{dev_h, tex_h};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    rpc_call(P_D3D8_OP_TEX_DESTROY, req, rep);
}

void PrivateDataStore::clear() noexcept {
    while (head_) {
        Node *n = head_;
        head_ = n->next;
        if ((n->flags & D3DSPD_IUNKNOWN) != 0u && n->data) {
            static_cast<IUnknown *>(n->data)->Release();
        } else {
            bs_wine_patron_free(n->data);
        }
        bs_wine_patron_free(n);
    }
}

HRESULT PrivateDataStore::erase(REFGUID guid) noexcept {
    Node **pp = &head_;
    while (*pp) {
        if (guid_eq((*pp)->guid, guid)) {
            Node *n = *pp;
            *pp = n->next;
            if ((n->flags & D3DSPD_IUNKNOWN) != 0u && n->data) {
                static_cast<IUnknown *>(n->data)->Release();
            } else {
                bs_wine_patron_free(n->data);
            }
            bs_wine_patron_free(n);
            return D3D_OK;
        }
        pp = &(*pp)->next;
    }
    return D3D_OK;
}

HRESULT PrivateDataStore::set(REFGUID guid, const void *data, DWORD size, DWORD flags) noexcept {
    if (!data) return D3DERR_INVALIDCALL;
    if ((flags & D3DSPD_IUNKNOWN) != 0u && size != sizeof(IUnknown *)) return D3DERR_INVALIDCALL;
    erase(guid);
    auto *n = static_cast<Node *>(bs_wine_patron_calloc(1u, sizeof(Node)));
    if (!n) return E_OUTOFMEMORY;
    bs_wine_patron_copy(&n->guid, &guid, sizeof(GUID));
    if ((flags & D3DSPD_IUNKNOWN) != 0u) {
        auto *unk = const_cast<IUnknown *>(static_cast<const IUnknown *>(data));
        unk->AddRef();
        n->data = unk;
    } else {
        n->data = bs_wine_patron_calloc(1u, size ? size : 1u);
        if (!n->data) {
            bs_wine_patron_free(n);
            return E_OUTOFMEMORY;
        }
        if (size) bs_wine_patron_copy(n->data, data, size);
    }
    n->size = size;
    n->flags = flags;
    n->next = head_;
    head_ = n;
    return D3D_OK;
}

HRESULT PrivateDataStore::get(REFGUID guid, void *data, DWORD *size) const noexcept {
    if (!size) return D3DERR_INVALIDCALL;
    for (const Node *n = head_; n; n = n->next) {
        if (!guid_eq(n->guid, guid)) continue;
        if (*size < n->size || !data) {
            *size = n->size;
            return D3DERR_MOREDATA;
        }
        if ((n->flags & D3DSPD_IUNKNOWN) != 0u) {
            auto *unk = static_cast<IUnknown *>(n->data);
            if (unk) unk->AddRef();
            *static_cast<IUnknown **>(data) = unk;
        } else if (n->size) {
            bs_wine_patron_copy(data, n->data, n->size);
        }
        *size = n->size;
        return D3D_OK;
    }
    return D3DERR_NOTFOUND;
}

} // namespace d3d8::pe
