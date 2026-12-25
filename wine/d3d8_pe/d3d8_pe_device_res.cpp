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

HRESULT make_standalone_surf(IDirect3DDevice8 *dev, const p_d3d8_wire_tex_create_req_t &req,
                             IDirect3DSurface8 **out) noexcept {
    if (!out) return D3DERR_INVALIDCALL;
    *out = nullptr;
    p_d3d8_wire_res_rep_t rep{0, 0u, 0u, 0u};
    HRESULT hr = send_tex_create(req, rep);
    if (FAILED(hr)) return hr;
    D3DSURFACE_DESC d;
    d.Format = static_cast<D3DFORMAT>(req.format);
    d.Type = D3DRTYPE_SURFACE;
    d.Usage = req.usage;
    d.Pool = static_cast<D3DPOOL>(req.pool);
    d.Size = pe_calc_surface_bytes(d.Format, req.width, req.height);
    d.MultiSampleType = static_cast<D3DMULTISAMPLE_TYPE>(req.msaa);
    d.Width = req.width;
    d.Height = req.height;
    bool lk = (req.lockable != 0u) || (req.pool != P_D3D8_POOL_DEFAULT);
    SurfaceInit si{dev, nullptr, rep.handle, d, req.dev_h, 0u, 0u, true, lk};
    auto *surf = create_com<SurfaceObject>(si);
    if (!surf) {
        pe_destroy_tex_rpc(req.dev_h, rep.handle);
        return E_OUTOFMEMORY;
    }
    *out = surf;
    return D3D_OK;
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

HRESULT STDMETHODCALLTYPE DeviceObject::CreateVertexBuffer(UINT len, DWORD usage, DWORD fvf,
                                                           D3DPOOL pool,
                                                           IDirect3DVertexBuffer8 **out) {
    if (!out || len == 0u) return D3DERR_INVALIDCALL;
    *out = nullptr;
    p_d3d8_wire_buf_create_req_t req{dev_h_, len, usage, fvf, P_D3D8_FMT_UNKNOWN,
                                     static_cast<uint32_t>(pool), 0u, 0u};
    p_d3d8_wire_res_rep_t rep{0, 0u, 0u, 0u};
    if (!rpc_call(P_D3D8_OP_BUF_CREATE, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    BufferInit bi{this, dev_h_, rep.handle, len, usage, fvf, D3DFMT_VERTEXDATA, pool};
    auto *vb = create_com<VertexBufferObject>(bi);
    if (!vb) {
        pe_destroy_buf_rpc(dev_h_, rep.handle);
        return E_OUTOFMEMORY;
    }
    *out = vb;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::CreateIndexBuffer(UINT len, DWORD usage, D3DFORMAT fmt,
                                                          D3DPOOL pool,
                                                          IDirect3DIndexBuffer8 **out) {
    if (!out || len == 0u) return D3DERR_INVALIDCALL;
    *out = nullptr;
    p_d3d8_wire_buf_create_req_t req{dev_h_, len, usage, 0u, static_cast<uint32_t>(fmt),
                                     static_cast<uint32_t>(pool), 1u, 0u};
    p_d3d8_wire_res_rep_t rep{0, 0u, 0u, 0u};
    if (!rpc_call(P_D3D8_OP_BUF_CREATE, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    BufferInit bi{this, dev_h_, rep.handle, len, usage, 0u, fmt, pool};
    auto *ib = create_com<IndexBufferObject>(bi);
    if (!ib) {
        pe_destroy_buf_rpc(dev_h_, rep.handle);
        return E_OUTOFMEMORY;
    }
    *out = ib;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::CreateRenderTarget(UINT w, UINT h, D3DFORMAT fmt,
                                                           D3DMULTISAMPLE_TYPE ms, WINBOOL lockable,
                                                           IDirect3DSurface8 **out) {
    p_d3d8_wire_tex_create_req_t req{dev_h_, P_D3D8_TEX_KIND_SURFACE, w, h, 1u, 1u,
                                     D3DUSAGE_RENDERTARGET, static_cast<uint32_t>(fmt),
                                     P_D3D8_POOL_DEFAULT, static_cast<uint32_t>(ms),
                                     lockable ? 1u : 0u, 0u};
    return make_standalone_surf(this, req, out);
}

HRESULT STDMETHODCALLTYPE DeviceObject::CreateDepthStencilSurface(UINT w, UINT h, D3DFORMAT fmt,
                                                                  D3DMULTISAMPLE_TYPE ms,
                                                                  IDirect3DSurface8 **out) {
    p_d3d8_wire_tex_create_req_t req{dev_h_, P_D3D8_TEX_KIND_SURFACE, w, h, 1u, 1u,
                                     D3DUSAGE_DEPTHSTENCIL, static_cast<uint32_t>(fmt),
                                     P_D3D8_POOL_DEFAULT, static_cast<uint32_t>(ms), 0u, 0u};
    return make_standalone_surf(this, req, out);
}

HRESULT STDMETHODCALLTYPE DeviceObject::CreateImageSurface(UINT w, UINT h, D3DFORMAT fmt,
                                                           IDirect3DSurface8 **out) {
    p_d3d8_wire_tex_create_req_t req{dev_h_, P_D3D8_TEX_KIND_SURFACE, w, h, 1u, 1u, 0u,
                                     static_cast<uint32_t>(fmt), P_D3D8_POOL_SYSTEMMEM, 0u, 1u, 0u};
    return make_standalone_surf(this, req, out);
}

} // namespace d3d8::pe
