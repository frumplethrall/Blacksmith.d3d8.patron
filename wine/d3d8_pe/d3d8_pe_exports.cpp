/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_exports.cpp
 * Official Microsoft DirectX 8.0 / 8.1 DLL exports and GUID definitions.
 */
#define INITGUID
#include <initguid.h>
#include <d3d8.h>

#include "d3d8_pe_d3d.hpp"
#include "p_d3d8_wire.h"

namespace {

char *alloc_err_str(const char *msg) noexcept {
    size_t len = 0u;
    while (msg && msg[len] != '\0') ++len;
    auto *out = static_cast<char *>(bs_wine_patron_calloc(1u, len + 1u));
    if (out && len > 0u) bs_wine_patron_copy(out, msg, len);
    return out;
}

uint32_t count_vs_decl(const DWORD *decl) noexcept {
    if (!decl) return 0u;
    for (uint32_t i = 0u; i < 4096u; ++i) {
        uint32_t tok = static_cast<uint32_t>(decl[i]);
        if (tok == 0xFFFFFFFFu) return i + 1u;
        uint32_t kind = (tok >> 29u) & 7u;
        if (kind == 4u) i += 4u * ((tok >> 25u) & 0xFu);
        else if (kind == 5u) i += (tok >> 24u) & 0x1Fu;
    }
    return 0u;
}

uint32_t count_sm1_func(const DWORD *func) noexcept {
    if (!func) return 0u;
    for (uint32_t i = 1u; i < 4096u; ++i) {
        uint32_t tok = static_cast<uint32_t>(func[i]);
        if (tok == 0x0000FFFFu) return i + 1u;
        uint32_t op = tok & 0xFFFFu;
        if (op == 0xFFFEu) i += (tok >> 16u) & 0x7FFFu;
        else if (op == 81u) i += 5u;
    }
    return 0u;
}

struct Sm1Spec {
    uint32_t tag;
    uint32_t max_minor;
    uint32_t caps_ver;
    bool     check_caps;
};

HRESULT validate_sm1(const DWORD *func, const Sm1Spec &spec, char **pp_err) noexcept {
    if (!func) return E_FAIL;
    uint32_t tok = static_cast<uint32_t>(func[0]);
    uint32_t maj = (tok >> 8u) & 0xFFu;
    uint32_t min = tok & 0xFFu;
    if ((tok & 0xFFFF0000u) != spec.tag || maj != 1u || min > spec.max_minor) {
        if (pp_err) *pp_err = alloc_err_str("Unsupported shader version");
        return E_FAIL;
    }
    if (spec.check_caps && tok > spec.caps_ver) {
        if (pp_err) *pp_err = alloc_err_str("Shader exceeds device caps");
        return E_FAIL;
    }
    if (count_sm1_func(func) == 0u) {
        if (pp_err) *pp_err = alloc_err_str("Unterminated shader");
        return E_FAIL;
    }
    return S_OK;
}

} // namespace

extern "C" {

void WINAPI DebugSetMute(void) {}

HRESULT WINAPI ValidatePixelShader(const DWORD *pPixelShader, const D3DCAPS8 *pCaps,
                                   BOOL bMustBeWithinCaps, char **ppErrorString) {
    if (ppErrorString) *ppErrorString = nullptr;
    Sm1Spec spec{0xFFFF0000u, 4u, pCaps ? static_cast<uint32_t>(pCaps->PixelShaderVersion) : 0u,
                 bMustBeWithinCaps && pCaps != nullptr};
    return validate_sm1(pPixelShader, spec, ppErrorString);
}

HRESULT WINAPI ValidateVertexShader(const DWORD *pVertexShader, const DWORD *pVertexDecl,
                                    const D3DCAPS8 *pCaps, BOOL bMustBeWithinCaps,
                                    char **ppErrorString) {
    if (ppErrorString) *ppErrorString = nullptr;
    if (pVertexDecl && count_vs_decl(pVertexDecl) == 0u) {
        if (ppErrorString) *ppErrorString = alloc_err_str("Unterminated vertex declaration");
        return E_FAIL;
    }
    Sm1Spec spec{0xFFFE0000u, 1u, pCaps ? static_cast<uint32_t>(pCaps->VertexShaderVersion) : 0u,
                 bMustBeWithinCaps && pCaps != nullptr};
    return validate_sm1(pVertexShader, spec, ppErrorString);
}

IDirect3D8 *WINAPI Direct3DCreate8(UINT SDKVersion) {
    if (SDKVersion != P_D3D8_SDK_VER_80 && SDKVersion != P_D3D8_SDK_VER_81) return nullptr;
    return d3d8::pe::create_d3d8(static_cast<uint32_t>(SDKVersion));
}

} // extern "C"
