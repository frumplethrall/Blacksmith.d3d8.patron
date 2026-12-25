/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_device_draw.cpp
 * Freestanding C++20 i386 COM implementation of IDirect3DDevice8 scene, clear,
 * stream/index binding, DrawPrimitive*, ProcessVertices, and patch methods.
 */
#include "d3d8_pe_buffers.hpp"
#include "d3d8_pe_conv.hpp"
#include "d3d8_pe_device.hpp"

namespace d3d8::pe {
namespace {

constexpr uint32_t kPrimMul[7] = {0u, 1u, 2u, 1u, 3u, 1u, 1u};
constexpr uint32_t kPrimAdd[7] = {0u, 0u, 0u, 1u, 0u, 2u, 2u};

uint32_t prim_vert_count(D3DPRIMITIVETYPE pt, UINT prim_cnt) noexcept {
    uint32_t t = static_cast<uint32_t>(pt);
    if (t < 1u || t > 6u || prim_cnt == 0u) return 0u;
    return static_cast<uint32_t>(prim_cnt) * kPrimMul[t] + kPrimAdd[t];
}

} // namespace

HRESULT STDMETHODCALLTYPE DeviceObject::BeginScene() {
    p_d3d8_wire_handle_req_t req{dev_h_, 0u};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_SCENE_BEGIN, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::EndScene() {
    p_d3d8_wire_handle_req_t req{dev_h_, 0u};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_SCENE_END, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::Clear(DWORD n, const D3DRECT *rects, DWORD flags,
                                              D3DCOLOR color, float z, DWORD stencil) {
    if (n > 0u && !rects) return D3DERR_INVALIDCALL;
    uint64_t rptr = (rects && n > 0u) ? static_cast<uint64_t>(reinterpret_cast<uintptr_t>(rects))
                                      : 0ull;
    p_d3d8_wire_clear_req_t req{rptr, dev_h_, (rects && n > 0u) ? n : 0u, flags, color, z, stencil};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    uint32_t pmask = (rects && n > 0u) ? BS_WPB_PTR_MASK_IN(0u) : 0u;
    if (!rpc_call_ptr(P_D3D8_OP_CLEAR, req, rep, pmask)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetStreamSource(UINT n, IDirect3DVertexBuffer8 *vb,
                                                        UINT stride) {
    if (n >= 8u) return D3DERR_INVALIDCALL;
    uint32_t bh = vb ? static_cast<VertexBufferObject *>(vb)->handle() : 0u;
    p_d3d8_wire_stream_req_t req{dev_h_, n, bh, stride};
    p_d3d8_wire_stream_req_t rep{0u, 0u, 0u, 0u};
    if (!rpc_call(P_D3D8_OP_STREAM_SET, req, rep)) return D3DERR_INVALIDCALL;
    if (!recording_sb_) {
        if (vb) vb->AddRef();
        if (bound_vb_[n]) bound_vb_[n]->Release();
        bound_vb_[n] = vb;
        bound_vb_stride_[n] = stride;
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetStreamSource(UINT n, IDirect3DVertexBuffer8 **vb,
                                                        UINT *stride) {
    if (n >= 8u || !vb || !stride) return D3DERR_INVALIDCALL;
    *vb = bound_vb_[n];
    if (*vb) (*vb)->AddRef();
    *stride = bound_vb_stride_[n];
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetIndices(IDirect3DIndexBuffer8 *ib, UINT base) {
    uint32_t bh = ib ? static_cast<IndexBufferObject *>(ib)->handle() : 0u;
    p_d3d8_wire_stream_req_t req{dev_h_, 0u, bh, base};
    p_d3d8_wire_stream_req_t rep{0u, 0u, 0u, 0u};
    if (!rpc_call(P_D3D8_OP_INDICES_SET, req, rep)) return D3DERR_INVALIDCALL;
    if (!recording_sb_) {
        if (ib) ib->AddRef();
        if (bound_ib_) bound_ib_->Release();
        bound_ib_ = ib;
        bound_base_vtx_ = base;
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetIndices(IDirect3DIndexBuffer8 **ib, UINT *base) {
    if (!ib || !base) return D3DERR_INVALIDCALL;
    *ib = bound_ib_;
    if (*ib) (*ib)->AddRef();
    *base = bound_base_vtx_;
    return D3D_OK;
}

} // namespace d3d8::pe
