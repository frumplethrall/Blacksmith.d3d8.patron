/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_buffers.hpp
 * Freestanding C++20 IDirect3DVertexBuffer8 & IDirect3DIndexBuffer8 COM shells
 * with zero-copy BS_WPB_PTR_MASK_IN(0u) host upload on Unlock().
 */
#ifndef D3D8_PE_BUFFERS_HPP
#define D3D8_PE_BUFFERS_HPP

#include "d3d8_pe_resource_base.hpp"
#include <cstdint>

namespace d3d8::pe {

struct BufferInit {
    IDirect3DDevice8 *dev;
    uint32_t          dev_h;
    uint32_t          buf_h;
    uint32_t          byte_size;
    DWORD             usage;
    DWORD             fvf;
    D3DFORMAT         format;
    D3DPOOL           pool;
};

class BufferStorage final {
public:
    explicit BufferStorage(uint32_t byte_size) noexcept;
    ~BufferStorage() noexcept;
    BufferStorage(const BufferStorage &) = delete;
    BufferStorage &operator=(const BufferStorage &) = delete;

    HRESULT lock(UINT off, UINT len, BYTE **out_ptr, DWORD flags) noexcept;
    HRESULT unlock(uint32_t dev_h, uint32_t buf_h) noexcept;

private:
    uint8_t *shadow_;
    uint32_t size_, lock_off_, lock_len_;
    DWORD    lock_flags_;
    bool     locked_;
};

class VertexBufferObject final : public ResourceObject<IDirect3DVertexBuffer8, VertexBufferObject> {
public:
    static inline constexpr const GUID &kIid = kIidD3DVertexBuffer8;

    explicit VertexBufferObject(const BufferInit &init) noexcept;
    ~VertexBufferObject() noexcept;

    HRESULT STDMETHODCALLTYPE Lock(UINT off, UINT len, BYTE **data, DWORD flags) override;
    HRESULT STDMETHODCALLTYPE Unlock() override;
    HRESULT STDMETHODCALLTYPE GetDesc(D3DVERTEXBUFFER_DESC *out_desc) override;

private:
    D3DVERTEXBUFFER_DESC desc_;
    BufferStorage        store_;
};

class IndexBufferObject final : public ResourceObject<IDirect3DIndexBuffer8, IndexBufferObject> {
public:
    static inline constexpr const GUID &kIid = kIidD3DIndexBuffer8;

    explicit IndexBufferObject(const BufferInit &init) noexcept;
    ~IndexBufferObject() noexcept;

    HRESULT STDMETHODCALLTYPE Lock(UINT off, UINT len, BYTE **data, DWORD flags) override;
    HRESULT STDMETHODCALLTYPE Unlock() override;
    HRESULT STDMETHODCALLTYPE GetDesc(D3DINDEXBUFFER_DESC *out_desc) override;

private:
    D3DINDEXBUFFER_DESC desc_;
    BufferStorage       store_;
};

} // namespace d3d8::pe
#endif /* D3D8_PE_BUFFERS_HPP */
