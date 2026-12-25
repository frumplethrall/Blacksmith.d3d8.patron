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

HRESULT STDMETHODCALLTYPE DeviceObject::DrawPrimitive(D3DPRIMITIVETYPE pt, UINT start, UINT cnt) {
    if (cnt == 0u) return D3DERR_INVALIDCALL;
    p_d3d8_wire_draw_req_t req{dev_h_, static_cast<uint32_t>(pt), start, cnt, 0u, 0u, 0u, 0u};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_DRAW_PRIM, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::DrawIndexedPrimitive(D3DPRIMITIVETYPE pt, UINT min_v,
                                                             UINT num_v, UINT start_i,
                                                             UINT prim_cnt) {
    if (prim_cnt == 0u) return D3DERR_INVALIDCALL;
    p_d3d8_wire_draw_req_t req{dev_h_, static_cast<uint32_t>(pt), min_v, prim_cnt,
                               num_v, start_i, bound_base_vtx_, 0u};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_DRAW_INDEXED, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::DrawPrimitiveUP(D3DPRIMITIVETYPE pt, UINT cnt,
                                                        const void *data, UINT stride) {
    uint32_t vc = prim_vert_count(pt, cnt);
    if (vc == 0u || !data || stride == 0u) return D3DERR_INVALIDCALL;
    p_d3d8_wire_draw_up_req_t req;
    req.vtx_ptr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(data));
    req.idx_ptr = 0ull;
    req.dev_h = dev_h_;
    req.prim_type = static_cast<uint32_t>(pt);
    req.prim_count = cnt;
    req.vtx_stride = stride;
    req.min_vtx = 0u;
    req.num_verts = vc;
    req.idx_fmt = 0u;
    req.vtx_bytes = vc * stride;
    req.idx_bytes = 0u;
    req.reserved = 0u;
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call_ptr(P_D3D8_OP_DRAW_PRIM_UP, req, rep, BS_WPB_PTR_MASK_IN(0u)))
        return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE pt, UINT min_v,
                                                               UINT num_v, UINT prim_cnt,
                                                               const void *idx_data,
                                                               D3DFORMAT idx_fmt,
                                                               const void *vtx_data, UINT stride) {
    uint32_t ic = prim_vert_count(pt, prim_cnt);
    if (ic == 0u || !idx_data || !vtx_data || stride == 0u || num_v == 0u)
        return D3DERR_INVALIDCALL;
    if (idx_fmt != D3DFMT_INDEX16 && idx_fmt != D3DFMT_INDEX32) return D3DERR_INVALIDCALL;
    uint32_t esz = (idx_fmt == D3DFMT_INDEX32) ? 4u : 2u;
    p_d3d8_wire_draw_up_req_t req;
    req.vtx_ptr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(vtx_data));
    req.idx_ptr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(idx_data));
    req.dev_h = dev_h_;
    req.prim_type = static_cast<uint32_t>(pt);
    req.prim_count = prim_cnt;
    req.vtx_stride = stride;
    req.min_vtx = min_v;
    req.num_verts = num_v;
    req.idx_fmt = static_cast<uint32_t>(idx_fmt);
    req.vtx_bytes = (min_v + num_v) * stride;
    req.idx_bytes = ic * esz;
    req.reserved = 0u;
    p_d3d8_wire_status_rep_t rep{0, 0u};
    uint32_t pmask = BS_WPB_PTR_MASK_IN(0u) | BS_WPB_PTR_MASK_IN(1u);
    if (!rpc_call_ptr(P_D3D8_OP_DRAW_INDEXED_UP, req, rep, pmask)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::ProcessVertices(UINT src, UINT dst, UINT cnt,
                                                        IDirect3DVertexBuffer8 *vb, DWORD flags) {
    if (!vb || cnt == 0u) return D3DERR_INVALIDCALL;
    uint32_t bh = static_cast<VertexBufferObject *>(vb)->handle();
    p_d3d8_wire_proc_vtx_req_t req{dev_h_, src, dst, cnt, bh, flags, 0u, 0u};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_PROCESS_VERTICES, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::DrawRectPatch(UINT h, const float *segs,
                                                      const D3DRECTPATCH_INFO *info) {
    p_d3d8_wire_patch_req_t req;
    req.segs_ptr = segs ? static_cast<uint64_t>(reinterpret_cast<uintptr_t>(segs)) : 0ull;
    req.dev_h = dev_h_;
    req.handle = h;
    req.kind = 0u;
    req.start_vtx = info ? (info->StartVertexOffsetHeight * info->Stride +
                            info->StartVertexOffsetWidth) : 0u;
    req.width = info ? info->Width : 0u;
    req.height = info ? info->Height : 0u;
    req.stride = info ? info->Stride : 0u;
    req.basis = info ? static_cast<uint32_t>(info->Basis) : 0u;
    req.order = info ? static_cast<uint32_t>(info->Order) : 0u;
    req.has_info = info ? 1u : 0u;
    req.reserved = 0u;
    req.pad = 0u;
    p_d3d8_wire_status_rep_t rep{0, 0u};
    uint32_t pm = segs ? BS_WPB_PTR_MASK_IN(0u) : 0u;
    if (!rpc_call_ptr(P_D3D8_OP_PATCH_DRAW, req, rep, pm)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::DrawTriPatch(UINT h, const float *segs,
                                                     const D3DTRIPATCH_INFO *info) {
    p_d3d8_wire_patch_req_t req;
    req.segs_ptr = segs ? static_cast<uint64_t>(reinterpret_cast<uintptr_t>(segs)) : 0ull;
    req.dev_h = dev_h_;
    req.handle = h;
    req.kind = 1u;
    req.start_vtx = info ? info->StartVertexOffset : 0u;
    req.width = info ? info->NumVertices : 0u;
    req.height = 1u;
    req.stride = req.width;
    req.basis = info ? static_cast<uint32_t>(info->Basis) : 0u;
    req.order = info ? static_cast<uint32_t>(info->Order) : 0u;
    req.has_info = info ? 1u : 0u;
    req.reserved = 0u;
    req.pad = 0u;
    p_d3d8_wire_status_rep_t rep{0, 0u};
    uint32_t pm = segs ? BS_WPB_PTR_MASK_IN(0u) : 0u;
    if (!rpc_call_ptr(P_D3D8_OP_PATCH_DRAW, req, rep, pm)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::DeletePatch(UINT h) {
    p_d3d8_wire_patch_req_t req;
    req.segs_ptr = 0ull;
    req.dev_h = dev_h_;
    req.handle = h;
    req.kind = 2u;
    req.start_vtx = 0u;
    req.width = 0u;
    req.height = 0u;
    req.stride = 0u;
    req.basis = 0u;
    req.order = 0u;
    req.has_info = 0u;
    req.reserved = 0u;
    req.pad = 0u;
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_PATCH_DRAW, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

} // namespace d3d8::pe
