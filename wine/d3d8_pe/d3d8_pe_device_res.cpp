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

HRESULT STDMETHODCALLTYPE DeviceObject::CopyRects(IDirect3DSurface8 *src, const RECT *rects,
                                                  UINT n, IDirect3DSurface8 *dst,
                                                  const POINT *pts) {
    if (!src || !dst) return D3DERR_INVALIDCALL;
    auto *s = static_cast<SurfaceObject *>(src);
    auto *d = static_cast<SurfaceObject *>(dst);
    uint32_t count = (rects && n > 0u) ? n : 1u;
    for (uint32_t i = 0u; i < count; ++i) {
        p_d3d8_wire_tex_copy_req_t req;
        req.dev_h = dev_h_;
        req.src_h = s->handle();
        req.dst_h = d->handle();
        req.flags = 0u;
        req.src_mip = s->mip();
        req.src_slice = s->slice();
        req.dst_mip = d->mip();
        req.dst_slice = d->slice();
        req.src_x = (rects && n > 0u) ? static_cast<uint32_t>(rects[i].left) : 0u;
        req.src_y = (rects && n > 0u) ? static_cast<uint32_t>(rects[i].top) : 0u;
        req.dst_x = pts ? static_cast<uint32_t>(pts[i].x) : req.src_x;
        req.dst_y = pts ? static_cast<uint32_t>(pts[i].y) : req.src_y;
        req.width = (rects && n > 0u) ? static_cast<uint32_t>(rects[i].right - rects[i].left) : s->desc().Width;
        req.height = (rects && n > 0u) ? static_cast<uint32_t>(rects[i].bottom - rects[i].top) : s->desc().Height;
        p_d3d8_wire_status_rep_t rep{0, 0u};
        if (!rpc_call(P_D3D8_OP_TEX_COPY_RECTS, req, rep)) return D3DERR_INVALIDCALL;
        if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::UpdateTexture(IDirect3DBaseTexture8 *src,
                                                      IDirect3DBaseTexture8 *dst) {
    if (!src || !dst || src->GetType() != dst->GetType()) return D3DERR_INVALIDCALL;
    uint32_t sh = 0u, dh = 0u, slices = 1u;
    D3DRESOURCETYPE t = src->GetType();
    if (t == D3DRTYPE_TEXTURE) {
        sh = static_cast<Texture2DObject *>(src)->handle();
        dh = static_cast<Texture2DObject *>(dst)->handle();
    } else if (t == D3DRTYPE_CUBETEXTURE) {
        sh = static_cast<CubeTextureObject *>(src)->handle();
        dh = static_cast<CubeTextureObject *>(dst)->handle();
        slices = 6u;
    } else if (t == D3DRTYPE_VOLUMETEXTURE) {
        auto *sv = static_cast<VolumeTextureObject *>(src);
        sh = sv->handle();
        dh = static_cast<VolumeTextureObject *>(dst)->handle();
        slices = sv->depth();
    } else {
        return D3DERR_INVALIDCALL;
    }
    uint32_t lvls = src->GetLevelCount();
    uint32_t dl = dst->GetLevelCount();
    if (dl < lvls) lvls = dl;
    for (uint32_t l = 0u; l < lvls; ++l) {
        for (uint32_t sl = 0u; sl < slices; ++sl) {
            p_d3d8_wire_tex_copy_req_t req{dev_h_, sh, dh, 0u, l, sl, l, sl, 0u, 0u, 0u, 0u, 0u, 0u};
            p_d3d8_wire_status_rep_t rep{0, 0u};
            if (!rpc_call(P_D3D8_OP_TEX_COPY_RECTS, req, rep)) return D3DERR_INVALIDCALL;
            if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
        }
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetFrontBuffer(IDirect3DSurface8 *dst) {
    if (!dst) return D3DERR_INVALIDCALL;
    auto *d = static_cast<SurfaceObject *>(dst);
    p_d3d8_wire_tex_copy_req_t req{dev_h_, 0u, d->handle(), 0u, 0u, 0u,
                                   d->mip(), d->slice(), 0u, 0u, 0u, 0u, 0u, 0u};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_TEX_COPY_RECTS, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetRenderTarget(IDirect3DSurface8 *rt,
                                                        IDirect3DSurface8 *ds) {
    auto *rts = static_cast<SurfaceObject *>(rt);
    auto *dss = static_cast<SurfaceObject *>(ds);
    uint32_t flags = (rts ? 1u : 0u) | 2u;
    p_d3d8_wire_rt_set_req_t req{dev_h_, rts ? rts->handle() : 0u, dss ? dss->handle() : 0u, flags};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_RT_SET, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    if (rts) {
        cur_rt_h_ = rts->handle();
        cur_rt_mip_ = rts->mip();
        cur_rt_slice_ = rts->slice();
        cur_rt_desc_ = rts->desc();
    }
    ds_overridden_ = true;
    cur_ds_h_ = dss ? dss->handle() : 0u;
    if (dss) cur_ds_desc_ = dss->desc();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetPaletteEntries(UINT idx, const PALETTEENTRY *ent) {
    if (!ent || idx >= 256u) return D3DERR_INVALIDCALL;
    p_d3d8_wire_palette_t req;
    req.dev_h = dev_h_;
    req.palette_idx = idx;
    req.flags = 0u;
    req.reserved = 0u;
    for (uint32_t i = 0u; i < 256u; ++i) {
        req.entries[i] = static_cast<uint32_t>(ent[i].peRed) |
                         (static_cast<uint32_t>(ent[i].peGreen) << 8) |
                         (static_cast<uint32_t>(ent[i].peBlue) << 16) |
                         (static_cast<uint32_t>(ent[i].peFlags) << 24);
    }
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_PALETTE_SET, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetPaletteEntries(UINT idx, PALETTEENTRY *ent) {
    if (!ent || idx >= 256u) return D3DERR_INVALIDCALL;
    p_d3d8_wire_handle_req_t req{dev_h_, idx};
    p_d3d8_wire_palette_t rep;
    if (!rpc_call(P_D3D8_OP_PALETTE_GET, req, rep)) return D3DERR_INVALIDCALL;
    if (static_cast<int32_t>(rep.reserved) != P_D3D8_OK) {
        return to_hresult(static_cast<int32_t>(rep.reserved));
    }
    for (uint32_t i = 0u; i < 256u; ++i) {
        uint32_t v = rep.entries[i];
        ent[i].peRed = static_cast<BYTE>(v & 0xFFu);
        ent[i].peGreen = static_cast<BYTE>((v >> 8) & 0xFFu);
        ent[i].peBlue = static_cast<BYTE>((v >> 16) & 0xFFu);
        ent[i].peFlags = static_cast<BYTE>((v >> 24) & 0xFFu);
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE DeviceObject::SetCurrentTexturePalette(UINT idx) {
    if (idx >= 256u) return D3DERR_INVALIDCALL;
    p_d3d8_wire_handle_req_t req{dev_h_, idx};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_PALETTE_BIND, req, rep)) return D3DERR_INVALIDCALL;
    return to_hresult(rep.status);
}

HRESULT STDMETHODCALLTYPE DeviceObject::GetCurrentTexturePalette(UINT *idx) {
    if (!idx) return D3DERR_INVALIDCALL;
    p_d3d8_wire_handle_req_t req{dev_h_, 0xFFFFFFFFu};
    p_d3d8_wire_status_rep_t rep{0, 0u};
    if (!rpc_call(P_D3D8_OP_PALETTE_BIND, req, rep)) return D3DERR_INVALIDCALL;
    if (rep.status != P_D3D8_OK) return to_hresult(rep.status);
    *idx = rep.value;
    return D3D_OK;
}

} // namespace d3d8::pe
