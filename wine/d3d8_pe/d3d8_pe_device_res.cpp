/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_device_res.cpp
 * Freestanding C++20 IDirect3DDevice8 Kind 4 resource creation, copy, palette,
 * and render-target binding methods over Guest RPC.
 */
#include "d3d8_pe_buffers.hpp"
#include "d3d8_pe_device.hpp"
#include "d3d8_pe_surface.hpp"
#include "d3d8_pe_textures.hpp"
#include "d3d8_pe_volume.hpp"

namespace d3d8::pe {
namespace {

HRESULT send_tex_create(const p_d3d8_wire_tex_create_req_t &req,
                        p_d3d8_wire_res_rep_t &rep) noexcept {
    if (!rpc_call(P_D3D8_OP_TEX_CREATE, req, rep)) return D3DERR_INVALIDCALL;
    return (rep.status == P_D3D8_OK) ? D3D_OK : to_hresult(rep.status);
}

} // namespace

HRESULT STDMETHODCALLTYPE DeviceObject::CreateTexture(UINT w, UINT h, UINT lvls, DWORD usage,
                                                      D3DFORMAT fmt, D3DPOOL pool,
                                                      IDirect3DTexture8 **out) {
    if (!out) return D3DERR_INVALIDCALL;
    *out = nullptr;
    p_d3d8_wire_tex_create_req_t req{dev_h_, P_D3D8_TEX_KIND_2D, w, h, 1u, lvls, usage,
                                     static_cast<uint32_t>(fmt), static_cast<uint32_t>(pool), 0u, 0u, 0u};
    p_d3d8_wire_res_rep_t rep{0, 0u, 0u, 0u};
    HRESULT hr = send_tex_create(req, rep);
    if (FAILED(hr)) return hr;
    TexInit ti{this, dev_h_, rep.handle, w, h, 1u, rep.resolved_levels, usage, fmt, pool};
    auto *tex = create_com<Texture2DObject>(ti);
    if (!tex) {
        pe_destroy_tex_rpc(dev_h_, rep.handle);
        return E_OUTOFMEMORY;
    }
    *out = tex;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::CreateVolumeTexture(UINT w, UINT h, UINT d, UINT lvls,
                                                            DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                                            IDirect3DVolumeTexture8 **out) {
    if (!out) return D3DERR_INVALIDCALL;
    *out = nullptr;
    p_d3d8_wire_tex_create_req_t req{dev_h_, P_D3D8_TEX_KIND_VOLUME, w, h, d, lvls, usage,
                                     static_cast<uint32_t>(fmt), static_cast<uint32_t>(pool), 0u, 0u, 0u};
    p_d3d8_wire_res_rep_t rep{0, 0u, 0u, 0u};
    HRESULT hr = send_tex_create(req, rep);
    if (FAILED(hr)) return hr;
    TexInit ti{this, dev_h_, rep.handle, w, h, d, rep.resolved_levels, usage, fmt, pool};
    auto *tex = create_com<VolumeTextureObject>(ti);
    if (!tex) {
        pe_destroy_tex_rpc(dev_h_, rep.handle);
        return E_OUTOFMEMORY;
    }
    *out = tex;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::CreateCubeTexture(UINT edge, UINT lvls, DWORD usage,
                                                          D3DFORMAT fmt, D3DPOOL pool,
                                                          IDirect3DCubeTexture8 **out) {
    if (!out) return D3DERR_INVALIDCALL;
    *out = nullptr;
    p_d3d8_wire_tex_create_req_t req{dev_h_, P_D3D8_TEX_KIND_CUBE, edge, edge, 1u, lvls, usage,
                                     static_cast<uint32_t>(fmt), static_cast<uint32_t>(pool), 0u, 0u, 0u};
    p_d3d8_wire_res_rep_t rep{0, 0u, 0u, 0u};
    HRESULT hr = send_tex_create(req, rep);
    if (FAILED(hr)) return hr;
    TexInit ti{this, dev_h_, rep.handle, edge, edge, 1u, rep.resolved_levels, usage, fmt, pool};
    auto *tex = create_com<CubeTextureObject>(ti);
    if (!tex) {
        pe_destroy_tex_rpc(dev_h_, rep.handle);
        return E_OUTOFMEMORY;
    }
    *out = tex;
    return D3D_OK;
}

} // namespace d3d8::pe
