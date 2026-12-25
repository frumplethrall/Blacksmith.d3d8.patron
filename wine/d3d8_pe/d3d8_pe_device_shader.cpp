/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_device_shader.cpp
 * Freestanding C++20 i386 COM implementation of all 15 IDirect3DDevice8 vertex
 * and pixel shader methods over Guest RPC (zero CRT/C++ runtime relocs).
 */
#include "d3d8_pe_device.hpp"
#include "d3d8_pe_conv.hpp"

namespace d3d8::pe {

struct DeviceObject::ShaderNode {
    ShaderNode *next;
    uint32_t    handle;
    uint32_t    decl_bytes;
    uint32_t    func_bytes;
    DWORD      *decl_copy;
    DWORD      *func_copy;
    bool        is_ps;
};

namespace {

DWORD *dup_dwords(const DWORD *src, uint32_t cnt) noexcept {
    if (!src || cnt == 0u) return nullptr;
    auto *p = static_cast<DWORD *>(HeapAlloc(GetProcessHeap(), 0u, cnt * 4u));
    if (!p) return nullptr;
    for (uint32_t i = 0u; i < cnt; ++i) p[i] = src[i];
    return p;
}

uint32_t count_vdecl_dwords(const DWORD *decl) noexcept {
    if (!decl) return 0u;
    for (uint32_t i = 0u; i < 512u; ) {
        uint32_t w = decl[i++];
        uint32_t kind = (w >> 29) & 7u;
        if (kind == 7u) return i;
        if (kind == 4u) {
            uint32_t extra = ((w >> 25) & 0xFu) * 4u;
            if (extra > 512u - i) return 0u;
            i += extra;
        } else if (kind == 5u) {
            uint32_t extra = (w >> 24) & 0x1Fu;
            if (extra > 512u - i) return 0u;
            i += extra;
        }
    }
    return 0u;
}

uint32_t count_shader_dwords(const DWORD *func) noexcept {
    if (!func) return 0u;
    uint32_t hdr = func[0] & 0xFFFF0000u;
    if (hdr != 0xFFFE0000u && hdr != 0xFFFF0000u) return 0u;
    for (uint32_t i = 1u; i < 1024u; ) {
        uint32_t w = func[i];
        if ((w & 0x80000000u) != 0u) {
            ++i;
            continue;
        }
        uint32_t op = w & 0xFFFFu;
        if (op == 0xFFFFu) return i + 1u;
        if (op == 0xFFFEu) {
            uint32_t skip = (w >> 16) & 0x7FFFu;
            if (skip >= 1024u - i) return 0u;
            i += 1u + skip;
            continue;
        }
        if (op == 81u) {
            if (i + 6u > 1024u) return 0u;
            i += 6u;
            continue;
        }
        ++i;
    }
    return 0u;
}

HRESULT copy_blob_out(const DWORD *src, uint32_t bytes, void *data, DWORD *sz) noexcept {
    if (!sz) return D3DERR_INVALIDCALL;
    if (!data) {
        *sz = bytes;
        return D3D_OK;
    }
    if (*sz < bytes) {
        *sz = bytes;
        return D3DERR_MOREDATA;
    }
    auto *dst = static_cast<DWORD *>(data);
    uint32_t n = bytes / 4u;
    for (uint32_t i = 0u; i < n; ++i) dst[i] = src[i];
    *sz = bytes;
    return D3D_OK;
}

HRESULT set_const_rpc(uint32_t dev_h, uint32_t op, uint32_t max_r,
                      DWORD reg, const void *data, DWORD cnt) noexcept {
    if (!data || cnt == 0u || reg >= max_r || cnt > max_r - reg) return D3DERR_INVALIDCALL;
    p_d3d8_wire_shader_const_t req;
    req.dev_h = dev_h;
    req.start_reg = reg;
    req.vec4_count = cnt;
    req.reserved = 0u;
    const auto *src = static_cast<const float *>(data);
    uint32_t nf = cnt * 4u;
    for (uint32_t i = 0u; i < nf; ++i) req.data[i] = src[i];
    p_d3d8_wire_status_rep_t rep{};
    if (!rpc_call(op, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT get_const_rpc(uint32_t dev_h, uint32_t op, uint32_t max_r,
                      DWORD reg, void *data, DWORD cnt) noexcept {
    if (!data || cnt == 0u || reg >= max_r || cnt > max_r - reg) return D3DERR_INVALIDCALL;
    p_d3d8_wire_const_get_req_t req{dev_h, reg, cnt, 0u};
    p_d3d8_wire_shader_const_t rep;
    if (!rpc_call(op, req, rep)) return D3DERR_INVALIDCALL;
    auto *dst = static_cast<float *>(data);
    uint32_t nf = cnt * 4u;
    for (uint32_t i = 0u; i < nf; ++i) dst[i] = rep.data[i];
    return D3D_OK;
}

} // namespace

void DeviceObject::free_shader_cache() noexcept {
    while (sh_head_) {
        ShaderNode *n = sh_head_;
        sh_head_ = n->next;
        if (n->decl_copy) HeapFree(GetProcessHeap(), 0u, n->decl_copy);
        if (n->func_copy) HeapFree(GetProcessHeap(), 0u, n->func_copy);
        HeapFree(GetProcessHeap(), 0u, n);
    }
}

HRESULT STDMETHODCALLTYPE DeviceObject::CreateVertexShader(const DWORD *decl, const DWORD *func,
                                                           DWORD *out_h, DWORD usage) {
    if (!decl || !out_h) return D3DERR_INVALIDCALL;
    uint32_t decl_dw = count_vdecl_dwords(decl);
    uint32_t func_dw = func ? count_shader_dwords(func) : 0u;
    if (decl_dw == 0u || (func && func_dw == 0u)) return D3DERR_INVALIDCALL;
    p_d3d8_wire_vs_create_req_t req{
        static_cast<uint64_t>(reinterpret_cast<uintptr_t>(decl)),
        static_cast<uint64_t>(reinterpret_cast<uintptr_t>(func)),
        dev_h_, decl_dw, func_dw, usage,
    };
    p_d3d8_wire_res_rep_t rep{};
    uint32_t pmask = BS_WPB_PTR_MASK_IN(0u) | (func ? BS_WPB_PTR_MASK_IN(1u) : 0u);
    if (!rpc_call_ptr(P_D3D8_OP_VS_CREATE, req, rep, pmask)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK || rep.handle == 0u) return to_hresult(rep.status);
    auto *n = static_cast<ShaderNode *>(HeapAlloc(GetProcessHeap(), 0u, sizeof(ShaderNode)));
    if (n) {
        n->next = sh_head_;
        n->handle = rep.handle;
        n->decl_bytes = decl_dw * 4u;
        n->func_bytes = func_dw * 4u;
        n->decl_copy = dup_dwords(decl, decl_dw);
        n->func_copy = dup_dwords(func, func_dw);
        n->is_ps = false;
        sh_head_ = n;
    }
    *out_h = rep.handle;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetVertexShader(DWORD h) {
    p_d3d8_wire_handle_req_t req{dev_h_, h};
    p_d3d8_wire_status_rep_t rep{};
    if (!rpc_call(P_D3D8_OP_VS_BIND, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetVertexShader(DWORD *h) {
    if (!h) return D3DERR_INVALIDCALL;
    p_d3d8_wire_handle_req_t req{dev_h_, 0xFFFFFFFFu};
    p_d3d8_wire_status_rep_t rep{};
    if (!rpc_call(P_D3D8_OP_VS_BIND, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    *h = rep.value;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::DeleteVertexShader(DWORD h) {
    p_d3d8_wire_handle_req_t req{dev_h_, h};
    p_d3d8_wire_status_rep_t rep{};
    if (!rpc_call(P_D3D8_OP_VS_DESTROY, req, rep)) return D3DERR_INVALIDCALL;
    ShaderNode **pp = &sh_head_;
    while (*pp) {
        if (!(*pp)->is_ps && (*pp)->handle == h) {
            ShaderNode *dead = *pp;
            *pp = dead->next;
            if (dead->decl_copy) HeapFree(GetProcessHeap(), 0u, dead->decl_copy);
            if (dead->func_copy) HeapFree(GetProcessHeap(), 0u, dead->func_copy);
            HeapFree(GetProcessHeap(), 0u, dead);
            break;
        }
        pp = &(*pp)->next;
    }
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetVertexShaderConstant(DWORD reg, const void *data,
                                                                DWORD cnt) {
    return set_const_rpc(dev_h_, P_D3D8_OP_VS_SET_CONST, 96u, reg, data, cnt);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetVertexShaderConstant(DWORD reg, void *data, DWORD cnt) {
    return get_const_rpc(dev_h_, P_D3D8_OP_VS_GET_CONST, 96u, reg, data, cnt);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetVertexShaderDeclaration(DWORD h, void *data, DWORD *sz) {
    for (ShaderNode *n = sh_head_; n; n = n->next) {
        if (!n->is_ps && n->handle == h) return copy_blob_out(n->decl_copy, n->decl_bytes, data, sz);
    }
    return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetVertexShaderFunction(DWORD h, void *data, DWORD *sz) {
    for (ShaderNode *n = sh_head_; n; n = n->next) {
        if (!n->is_ps && n->handle == h) return copy_blob_out(n->func_copy, n->func_bytes, data, sz);
    }
    return D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE DeviceObject::CreatePixelShader(const DWORD *fn, DWORD *out_h) {
    if (!fn || !out_h) return D3DERR_INVALIDCALL;
    uint32_t func_dw = count_shader_dwords(fn);
    if (func_dw < 2u) return D3DERR_INVALIDCALL;
    p_d3d8_wire_ps_create_req_t req{
        static_cast<uint64_t>(reinterpret_cast<uintptr_t>(fn)),
        dev_h_, func_dw, 0u, 0u,
    };
    p_d3d8_wire_res_rep_t rep{};
    if (!rpc_call_ptr(P_D3D8_OP_PS_CREATE, req, rep, BS_WPB_PTR_MASK_IN(0u))) {
        return D3DERR_INVALIDCALL;
    }
    if (rep.status != P_D3D8_OK || rep.handle == 0u) return to_hresult(rep.status);
    auto *n = static_cast<ShaderNode *>(HeapAlloc(GetProcessHeap(), 0u, sizeof(ShaderNode)));
    if (n) {
        n->next = sh_head_;
        n->handle = rep.handle;
        n->decl_bytes = 0u;
        n->func_bytes = func_dw * 4u;
        n->decl_copy = nullptr;
        n->func_copy = dup_dwords(fn, func_dw);
        n->is_ps = true;
        sh_head_ = n;
    }
    *out_h = rep.handle;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetPixelShader(DWORD h) {
    p_d3d8_wire_handle_req_t req{dev_h_, h};
    p_d3d8_wire_status_rep_t rep{};
    if (!rpc_call(P_D3D8_OP_PS_BIND, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetPixelShader(DWORD *h) {
    if (!h) return D3DERR_INVALIDCALL;
    p_d3d8_wire_handle_req_t req{dev_h_, 0xFFFFFFFFu};
    p_d3d8_wire_status_rep_t rep{};
    if (!rpc_call(P_D3D8_OP_PS_BIND, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    *h = rep.value;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::DeletePixelShader(DWORD h) {
    p_d3d8_wire_handle_req_t req{dev_h_, h};
    p_d3d8_wire_status_rep_t rep{};
    if (!rpc_call(P_D3D8_OP_PS_DESTROY, req, rep)) return D3DERR_INVALIDCALL;
    ShaderNode **pp = &sh_head_;
    while (*pp) {
        if ((*pp)->is_ps && (*pp)->handle == h) {
            ShaderNode *dead = *pp;
            *pp = dead->next;
            if (dead->func_copy) HeapFree(GetProcessHeap(), 0u, dead->func_copy);
            HeapFree(GetProcessHeap(), 0u, dead);
            break;
        }
        pp = &(*pp)->next;
    }
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetPixelShaderConstant(DWORD reg, const void *data,
                                                               DWORD cnt) {
    return set_const_rpc(dev_h_, P_D3D8_OP_PS_SET_CONST, 8u, reg, data, cnt);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetPixelShaderConstant(DWORD reg, void *data, DWORD cnt) {
    return get_const_rpc(dev_h_, P_D3D8_OP_PS_GET_CONST, 8u, reg, data, cnt);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetPixelShaderFunction(DWORD h, void *data, DWORD *sz) {
    for (ShaderNode *n = sh_head_; n; n = n->next) {
        if (n->is_ps && n->handle == h) return copy_blob_out(n->func_copy, n->func_bytes, data, sz);
    }
    return D3DERR_INVALIDCALL;
}

} // namespace d3d8::pe
