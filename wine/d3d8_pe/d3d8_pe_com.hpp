/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_com.hpp
 * Freestanding C++20 i386 COM base template (MSVC single-inheritance vtable ABI,
 * zero virtual destructors, zero CRT heap/C++ runtime imports).
 */
#ifndef D3D8_PE_COM_HPP
#define D3D8_PE_COM_HPP

#include <d3d8.h>
#include "bs_wine_patron_bridge.h"
#include "p_d3d8_wire.h"

#include <array>
#include <cstdint>
#include <new>
#include <utility>

namespace d3d8::pe {

constexpr GUID kIidIUnknown = {
    0x00000000u, 0x0000u, 0x0000u, {0xC0u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x46u},
};
constexpr GUID kIidD3DDevice8 = {
    0x7385E5DFu, 0x8FE8u, 0x41D5u, {0x86u, 0xB6u, 0xD7u, 0xB4u, 0x85u, 0x47u, 0xB6u, 0xCFu},
};
constexpr GUID kIidD3DSwapChain8 = {
    0x928C088Bu, 0x76B9u, 0x4C6Bu, {0xA5u, 0x36u, 0xA5u, 0x90u, 0x85u, 0x38u, 0x76u, 0xCDu},
};
constexpr GUID kIidD3DSurface8 = {
    0xB96EEBCAu, 0xB326u, 0x4EA5u, {0x88u, 0x2Fu, 0x2Fu, 0xF5u, 0xBAu, 0xE0u, 0x21u, 0xDDu},
};
constexpr GUID kIidD3DResource8 = {
    0x1B36BB7Bu, 0x09B7u, 0x410Au, {0xB4u, 0x45u, 0x7Du, 0x14u, 0x30u, 0xD7u, 0xB3u, 0x3Fu},
};
constexpr GUID kIidD3DVertexBuffer8 = {
    0x8AEEEAC7u, 0x05F9u, 0x44D4u, {0xB5u, 0x91u, 0x00u, 0x0Bu, 0x0Du, 0xF1u, 0xCBu, 0x95u},
};
constexpr GUID kIidD3DIndexBuffer8 = {
    0x0E689C9Au, 0x053Du, 0x44A0u, {0x9Du, 0x92u, 0xDBu, 0x0Eu, 0x3Du, 0x75u, 0x0Fu, 0x86u},
};
constexpr GUID kIidD3DBaseTexture8 = {
    0xB4211CFAu, 0x51B9u, 0x4A9Fu, {0xABu, 0x78u, 0xDBu, 0x99u, 0xB2u, 0xBBu, 0x67u, 0x8Eu},
};
constexpr GUID kIidD3DTexture8 = {
    0xE4CDD575u, 0x2866u, 0x4F01u, {0xB1u, 0x2Eu, 0x7Eu, 0xECu, 0xE1u, 0xECu, 0x93u, 0x58u},
};
constexpr GUID kIidD3DCubeTexture8 = {
    0x3EE5B968u, 0x2ACAu, 0x4C34u, {0x8Bu, 0xB5u, 0x7Eu, 0x0Cu, 0x3Du, 0x19u, 0xB7u, 0x50u},
};
constexpr GUID kIidD3DVolumeTexture8 = {
    0x4B8AAAFAu, 0x140Fu, 0x42BAu, {0x91u, 0x31u, 0x59u, 0x7Eu, 0xAFu, 0xAAu, 0x2Eu, 0xADu},
};
constexpr GUID kIidD3DVolume8 = {
    0xBD7349F5u, 0x14F1u, 0x42E4u, {0x9Cu, 0x79u, 0x97u, 0x23u, 0x80u, 0xDBu, 0x40u, 0xC0u},
};

inline bool guid_eq(REFIID a, REFIID b) noexcept {
    if (a.Data1 != b.Data1 || a.Data2 != b.Data2 || a.Data3 != b.Data3) return false;
    for (uint32_t i = 0u; i < 8u; ++i) {
        if (a.Data4[i] != b.Data4[i]) return false;
    }
    return true;
}

struct HrEntry {
    int32_t code;
    HRESULT hr;
};

constexpr std::array<HrEntry, 6> kHrMap = {{
    {P_D3D8_OK,           D3D_OK},
    {P_D3D8_ERR_INVALID,  D3DERR_INVALIDCALL},
    {P_D3D8_ERR_NOMEM,    E_OUTOFMEMORY},
    {P_D3D8_ERR_NOTAVAIL, D3DERR_NOTAVAILABLE},
    {P_D3D8_ERR_UNSUPP,   D3DERR_NOTAVAILABLE},
    {P_D3D8_ERR_DEVLOST,  D3DERR_DEVICELOST},
}};

constexpr HRESULT to_hresult(int32_t rc) noexcept {
    for (const auto &entry : kHrMap) {
        if (entry.code == rc) return entry.hr;
    }
    return D3DERR_INVALIDCALL;
}

template <typename Iface, typename Derived>
class ComObject : public Iface {
protected:
    ComObject() noexcept : refs_(1) {}
    ~ComObject() noexcept = default;

public:
    ComObject(const ComObject &) = delete;
    ComObject &operator=(const ComObject &) = delete;

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **ppv) override {
        if (!ppv) return E_POINTER;
        *ppv = nullptr;
        if (guid_eq(riid, kIidIUnknown) || guid_eq(riid, Derived::kIid)) {
            *ppv = static_cast<Iface *>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&refs_));
    }

    ULONG STDMETHODCALLTYPE Release() override {
        LONG left = InterlockedDecrement(&refs_);
        if (left == 0) {
            auto *self = static_cast<Derived *>(this);
            self->~Derived();
            bs_wine_patron_free(self);
            return 0u;
        }
        return static_cast<ULONG>(left);
    }

private:
    volatile LONG refs_;
};

template <typename Derived, typename... Args>
inline Derived *create_com(Args &&...args) noexcept {
    void *raw = bs_wine_patron_calloc(1u, sizeof(Derived));
    if (!raw) return nullptr;
    return ::new (raw) Derived(std::forward<Args>(args)...);
}

} // namespace d3d8::pe

#endif /* D3D8_PE_COM_HPP */
