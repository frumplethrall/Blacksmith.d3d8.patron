/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_buffers.cpp
 * Freestanding C++20 IDirect3DVertexBuffer8 & IDirect3DIndexBuffer8 shells.
 */
#include "d3d8_pe_buffers.hpp"

namespace d3d8::pe {

BufferStorage::BufferStorage(uint32_t byte_size) noexcept
    : shadow_(nullptr), size_(byte_size), lock_off_(0u), lock_len_(0u),
      lock_flags_(0u), locked_(false) {}

BufferStorage::~BufferStorage() noexcept {
    if (shadow_) bs_wine_patron_free(shadow_);
}

HRESULT BufferStorage::lock(UINT off, UINT len, BYTE **out_ptr, DWORD flags) noexcept {
    if (!out_ptr || off > size_) return D3DERR_INVALIDCALL;
    uint32_t span = len ? len : (size_ - off);
    if (span > size_ - off) return D3DERR_INVALIDCALL;
    if (!shadow_) {
        shadow_ = static_cast<uint8_t *>(bs_wine_patron_calloc(1u, size_ ? size_ : 1u));
        if (!shadow_) return E_OUTOFMEMORY;
    }
    lock_off_ = off;
    lock_len_ = span;
    lock_flags_ = flags;
    locked_ = true;
    *out_ptr = shadow_ + off;
    return D3D_OK;
}

HRESULT BufferStorage::unlock(uint32_t dev_h, uint32_t buf_h) noexcept {
    if (!locked_) return D3DERR_INVALIDCALL;
    locked_ = false;
    if ((lock_flags_ & D3DLOCK_READONLY) != 0u || lock_len_ == 0u) return D3D_OK;
    p_d3d8_wire_buf_upload_req_t req;
    req.data_ptr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(shadow_ + lock_off_));
    req.dev_h = dev_h;
    req.buf_h = buf_h;
    req.offset = lock_off_;
    req.byte_size = lock_len_;
    req.lock_flags = static_cast<uint32_t>(lock_flags_);
    req.reserved = 0u;
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call_ptr(P_D3D8_OP_BUF_UPLOAD, req, rep, BS_WPB_PTR_MASK_IN(0u))) {
        return D3DERR_INVALIDCALL;
    }
    return to_hresult(rep.status);
}

VertexBufferObject::VertexBufferObject(const BufferInit &i) noexcept
    : ResourceObject(),
      desc_{D3DFMT_VERTEXDATA, D3DRTYPE_VERTEXBUFFER, i.usage, i.pool, i.byte_size, i.fvf},
      store_(i.byte_size) {
    init_resource(i.dev, i.dev_h, i.buf_h, D3DRTYPE_VERTEXBUFFER);
}

VertexBufferObject::~VertexBufferObject() noexcept {
    pe_destroy_buf_rpc(dev_h_, res_h_);
    release_resource();
}

HRESULT STDMETHODCALLTYPE VertexBufferObject::Lock(UINT off, UINT len, BYTE **data, DWORD flags) {
    return store_.lock(off, len, data, flags);
}

HRESULT STDMETHODCALLTYPE VertexBufferObject::Unlock() { return store_.unlock(dev_h_, res_h_); }

HRESULT STDMETHODCALLTYPE VertexBufferObject::GetDesc(D3DVERTEXBUFFER_DESC *out_desc) {
    if (!out_desc) return D3DERR_INVALIDCALL;
    *out_desc = desc_;
    return D3D_OK;
}

IndexBufferObject::IndexBufferObject(const BufferInit &i) noexcept
    : ResourceObject(),
      desc_{i.format, D3DRTYPE_INDEXBUFFER, i.usage, i.pool, i.byte_size},
      store_(i.byte_size) {
    init_resource(i.dev, i.dev_h, i.buf_h, D3DRTYPE_INDEXBUFFER);
}

IndexBufferObject::~IndexBufferObject() noexcept {
    pe_destroy_buf_rpc(dev_h_, res_h_);
    release_resource();
}

HRESULT STDMETHODCALLTYPE IndexBufferObject::Lock(UINT off, UINT len, BYTE **data, DWORD flags) {
    return store_.lock(off, len, data, flags);
}

HRESULT STDMETHODCALLTYPE IndexBufferObject::Unlock() { return store_.unlock(dev_h_, res_h_); }

HRESULT STDMETHODCALLTYPE IndexBufferObject::GetDesc(D3DINDEXBUFFER_DESC *out_desc) {
    if (!out_desc) return D3DERR_INVALIDCALL;
    *out_desc = desc_;
    return D3D_OK;
}

} // namespace d3d8::pe
