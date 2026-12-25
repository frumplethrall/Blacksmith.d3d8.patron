/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_resource_base.hpp
 * Shared freestanding C++20 PrivateData store, format pitch helpers, and CRTP
 * IDirect3DResource8 / IDirect3DBaseTexture8 COM bases (zero CRT imports).
 */
#ifndef D3D8_PE_RESOURCE_BASE_HPP
#define D3D8_PE_RESOURCE_BASE_HPP

#include "d3d8_pe_com.hpp"
#include "d3d8_pe_conv.hpp"
#include <cstdint>

namespace d3d8::pe {

class PrivateDataStore final {
public:
    PrivateDataStore() noexcept : head_(nullptr) {}
    ~PrivateDataStore() noexcept = default;
    PrivateDataStore(const PrivateDataStore &) = delete;
    PrivateDataStore &operator=(const PrivateDataStore &) = delete;

    HRESULT set(REFGUID guid, const void *data, DWORD size, DWORD flags) noexcept;
    HRESULT get(REFGUID guid, void *data, DWORD *size) const noexcept;
    HRESULT erase(REFGUID guid) noexcept;
    void    clear() noexcept;

private:
    struct Node {
        GUID  guid;
        void *data;
        DWORD size;
        DWORD flags;
        Node *next;
    };
    Node *head_;
};

uint32_t pe_mip_dim(uint32_t base, uint32_t lvl) noexcept;
uint32_t pe_calc_row_pitch(D3DFORMAT fmt, uint32_t width) noexcept;
uint32_t pe_calc_surface_bytes(D3DFORMAT fmt, uint32_t width, uint32_t height) noexcept;
void     pe_destroy_buf_rpc(uint32_t dev_h, uint32_t buf_h) noexcept;
void     pe_destroy_tex_rpc(uint32_t dev_h, uint32_t tex_h) noexcept;

template <typename Iface, typename Derived>
class ResourceObject : public ComObject<Iface, Derived> {
protected:
    ResourceObject() noexcept
        : dev_(nullptr), dev_h_(0u), res_h_(0u), type_(D3DRTYPE_SURFACE), priority_(0u), priv_() {}
    ~ResourceObject() noexcept = default;

    void init_resource(IDirect3DDevice8 *dev, uint32_t dev_h, uint32_t res_h,
                       D3DRESOURCETYPE type) noexcept {
        dev_ = dev;
        dev_h_ = dev_h;
        res_h_ = res_h;
        type_ = type;
        if (dev_) dev_->AddRef();
    }
    void release_resource() noexcept {
        priv_.clear();
        if (dev_) dev_->Release();
        dev_ = nullptr;
    }

public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
        if (ppv && guid_eq(riid, kIidD3DResource8)) {
            *ppv = static_cast<IDirect3DResource8 *>(this);
            this->AddRef();
            return S_OK;
        }
        return ComObject<Iface, Derived>::QueryInterface(riid, ppv);
    }
    HRESULT STDMETHODCALLTYPE GetDevice(IDirect3DDevice8 **out_dev) override {
        if (!out_dev) return D3DERR_INVALIDCALL;
        *out_dev = dev_;
        if (dev_) dev_->AddRef();
        return D3D_OK;
    }
    HRESULT STDMETHODCALLTYPE SetPrivateData(REFGUID g, const void *d, DWORD s, DWORD f) override {
        return priv_.set(g, d, s, f);
    }
    HRESULT STDMETHODCALLTYPE GetPrivateData(REFGUID g, void *d, DWORD *s) override {
        return priv_.get(g, d, s);
    }
    HRESULT STDMETHODCALLTYPE FreePrivateData(REFGUID g) override { return priv_.erase(g); }
    DWORD   STDMETHODCALLTYPE SetPriority(DWORD p) override {
        DWORD prev = priority_;
        priority_ = p;
        return prev;
    }
    DWORD           STDMETHODCALLTYPE GetPriority() override { return priority_; }
    void            STDMETHODCALLTYPE PreLoad() override {}
    D3DRESOURCETYPE STDMETHODCALLTYPE GetType() override { return type_; }
    uint32_t handle() const noexcept { return res_h_; }
    uint32_t dev_h() const noexcept { return dev_h_; }

protected:
    IDirect3DDevice8 *dev_;
    uint32_t          dev_h_, res_h_;
    D3DRESOURCETYPE   type_;
    DWORD             priority_;
    PrivateDataStore  priv_;
};

} // namespace d3d8::pe
#endif /* D3D8_PE_RESOURCE_BASE_HPP */
