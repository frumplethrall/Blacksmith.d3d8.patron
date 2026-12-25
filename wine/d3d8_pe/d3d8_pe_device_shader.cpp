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

} // namespace d3d8::pe
