/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_device.c
 * Pure-C23 IDirect3DDevice8 COM implementation (all 105 Direct3D 8.1 methods)
 * bridged onto D3d8Rpc* (bs-patron-winegen).
 */
#ifndef CONST_VTABLE
#define CONST_VTABLE
#endif

#include "d3d8_pe_internal.h"

static void dev_release_bindings(d3d8_pe_dev_t *d) {
    for (uint32_t i = 0u; i < P_D3D8_MAX_STAGES; i++) {
        if (d->cur_tex[i]) {
            d->cur_tex[i]->lpVtbl->Release(d->cur_tex[i]);
            d->cur_tex[i] = NULL;
        }
    }
    for (uint32_t i = 0u; i < P_D3D8_MAX_STREAMS; i++) {
        if (d->cur_vb[i]) {
            d->cur_vb[i]->iface.lpVtbl->Release(&d->cur_vb[i]->iface);
            d->cur_vb[i] = NULL;
        }
        d->cur_vb_stride[i] = 0u;
    }
    if (d->cur_ib) {
        d->cur_ib->iface.lpVtbl->Release(&d->cur_ib->iface);
        d->cur_ib = NULL;
    }
    if (d->cur_rt) {
        d->cur_rt->iface.lpVtbl->Release(&d->cur_rt->iface);
        d->cur_rt = NULL;
    }
    if (d->cur_ds) {
        d->cur_ds->iface.lpVtbl->Release(&d->cur_ds->iface);
        d->cur_ds = NULL;
    }
}

static void dev_free_shader_recs(d3d8_pe_dev_t *d) {
    if (!d->shaders) return;
    for (uint32_t i = 0u; i < d->shader_cap; i++) {
        if (!d->shaders[i].in_use) continue;
        bs_wine_patron_free(d->shaders[i].decl);
        bs_wine_patron_free(d->shaders[i].func);
    }
    bs_wine_patron_free(d->shaders);
    d->shaders    = NULL;
    d->shader_cap = 0u;
}

static d3d8_pe_shader_rec_t *dev_find_shader(d3d8_pe_dev_t *d, uint32_t guest_h, uint8_t is_ps) {
    if (!d->shaders || guest_h == 0u) return NULL;
    for (uint32_t i = 0u; i < d->shader_cap; i++) {
        if (d->shaders[i].in_use && d->shaders[i].is_ps == is_ps &&
            d->shaders[i].guest_h == guest_h) {
            return &d->shaders[i];
        }
    }
    return NULL;
}

static d3d8_pe_shader_rec_t *dev_alloc_shader_rec(d3d8_pe_dev_t *d) {
    if (!d->shaders) {
        d->shaders = (d3d8_pe_shader_rec_t *)bs_wine_patron_calloc(D3D8_PE_MAX_SHADERS,
                                                                   sizeof(*d->shaders));
        if (!d->shaders) return NULL;
        d->shader_cap = D3D8_PE_MAX_SHADERS;
    }
    for (uint32_t i = 0u; i < d->shader_cap; i++) {
        if (!d->shaders[i].in_use) return &d->shaders[i];
    }
    return NULL;
}

/* ---- IUnknown ---- */

static HRESULT STDMETHODCALLTYPE dev_qi(IDirect3DDevice8 *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (d3d8_pe_guid_eq(riid, &IID_IUnknown) || d3d8_pe_guid_eq(riid, &IID_IDirect3DDevice8)) {
        This->lpVtbl->AddRef(This);
        *ppv = This;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE dev_addref(IDirect3DDevice8 *This) {
    return (ULONG)InterlockedIncrement(&((d3d8_pe_dev_t *)This)->refcount);
}

static ULONG STDMETHODCALLTYPE dev_release(IDirect3DDevice8 *This) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    ULONG ref = (ULONG)InterlockedDecrement(&d->refcount);
    if (ref == 0u) {
        dev_release_bindings(d);
        if (d->bb_surf) {
            d->bb_surf->iface.lpVtbl->Release(&d->bb_surf->iface);
            d->bb_surf = NULL;
        }
        if (d->auto_ds_surf) {
            d->auto_ds_surf->iface.lpVtbl->Release(&d->auto_ds_surf->iface);
            d->auto_ds_surf = NULL;
        }
        dev_free_shader_recs(d);
        if (d->dev_h) {
            (void)D3d8RpcDeviceDestroy(d->dev_h);
            d->dev_h = 0u;
        }
        if (d->d3d) {
            d->d3d->iface.lpVtbl->Release(&d->d3d->iface);
            d->d3d = NULL;
        }
        d->magic = 0u;
        bs_wine_patron_free(d);
    }
    return ref;
}

/* ---- Info, Cursor, SwapChain, Reset & Present ---- */

static HRESULT STDMETHODCALLTYPE dev_test_coop(IDirect3DDevice8 *This) {
    (void)This;
    return D3D_OK;
}

static UINT STDMETHODCALLTYPE dev_avail_tex_mem(IDirect3DDevice8 *This) {
    (void)This;
    p_d3d8_adapter_id_t aid;
    bs_wine_patron_zero(&aid, sizeof(aid));
    if (D3d8RpcGetAdapterId(&aid, (uint32_t)sizeof(aid)) == P_D3D8_OK && aid.video_mem_bytes > 0ull) {
        uint64_t capped = aid.video_mem_bytes;
        if (capped > 0x7FF00000ull) capped = 0x7FF00000ull; /* 2047 MiB cap for signed 32-bit games */
        return (UINT)(capped & ~0xFFFFFull);
    }
    return 512u * 1024u * 1024u;
}

static HRESULT STDMETHODCALLTYPE dev_discard_bytes(IDirect3DDevice8 *This, DWORD bytes) {
    (void)This;
    (void)bytes;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_d3d(IDirect3DDevice8 *This, IDirect3D8 **out) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!out || !d->d3d) return D3DERR_INVALIDCALL;
    d->d3d->iface.lpVtbl->AddRef(&d->d3d->iface);
    *out = &d->d3d->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_caps(IDirect3DDevice8 *This, D3DCAPS8 *out) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!out) return D3DERR_INVALIDCALL;
    p_d3d8_caps_t c;
    bs_wine_patron_zero(&c, sizeof(c));
    int32_t rc = D3d8RpcGetCaps(&c, (uint32_t)sizeof(c));
    if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
    d3d8_pe_fill_caps(out, &c, d->adapter, d->dev_type);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_disp_mode(IDirect3DDevice8 *This, D3DDISPLAYMODE *out) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!out || !d->d3d) return D3DERR_INVALIDCALL;
    return d->d3d->iface.lpVtbl->GetAdapterDisplayMode(&d->d3d->iface, d->adapter, out);
}

static HRESULT STDMETHODCALLTYPE dev_get_creation_params(IDirect3DDevice8 *This,
                                                         D3DDEVICE_CREATION_PARAMETERS *out) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!out) return D3DERR_INVALIDCALL;
    out->AdapterOrdinal = d->adapter;
    out->DeviceType     = d->dev_type;
    out->hFocusWindow   = d->focus_wnd;
    out->BehaviorFlags  = d->behavior_flags;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_set_cursor_props(IDirect3DDevice8 *This, UINT hx, UINT hy,
                                                      IDirect3DSurface8 *bmp) {
    (void)This;
    (void)hx;
    (void)hy;
    return bmp ? D3D_OK : D3DERR_INVALIDCALL;
}

static void STDMETHODCALLTYPE dev_set_cursor_pos(IDirect3DDevice8 *This, UINT x, UINT y, DWORD fl) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    (void)fl;
    d->cursor_x = x;
    d->cursor_y = y;
}

static WINBOOL STDMETHODCALLTYPE dev_show_cursor(IDirect3DDevice8 *This, WINBOOL show) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    WINBOOL prev = d->cursor_visible;
    d->cursor_visible = show ? TRUE : FALSE;
    return prev;
}

static HRESULT STDMETHODCALLTYPE dev_create_sc(IDirect3DDevice8 *This, D3DPRESENT_PARAMETERS *pp,
                                               IDirect3DSwapChain8 **out) {
    return d3d8_pe_create_swapchain((d3d8_pe_dev_t *)This, pp, out);
}

static HRESULT STDMETHODCALLTYPE dev_reset(IDirect3DDevice8 *This, D3DPRESENT_PARAMETERS *pp) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!pp) return D3DERR_INVALIDCALL;
    p_d3d8_present_params_t norm;
    d3d8_pe_pack_pp(&norm, pp, d->behavior_flags);

    uint32_t bb_h = 0u, ds_h = 0u;
    int32_t rc = D3d8RpcReset(d->dev_h, &norm, &bb_h, &ds_h);
    if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);

    d->pp = *pp;
    uint32_t w = pp->BackBufferWidth  ? pp->BackBufferWidth  : 640u;
    uint32_t h = pp->BackBufferHeight ? pp->BackBufferHeight : 480u;
    D3DFORMAT bf = (pp->BackBufferFormat != D3DFMT_UNKNOWN) ? pp->BackBufferFormat : D3DFMT_X8R8G8B8;

    dev_release_bindings(d);
    if (d->bb_surf) {
        d->bb_surf->tex_h  = bb_h;
        d->bb_surf->width  = w;
        d->bb_surf->height = h;
        d->bb_surf->format = bf;
        d->bb_surf->msaa   = pp->MultiSampleType;
    }
    if (d->auto_ds_surf) {
        d->auto_ds_surf->iface.lpVtbl->Release(&d->auto_ds_surf->iface);
        d->auto_ds_surf = NULL;
    }
    if (pp->EnableAutoDepthStencil && ds_h != 0u) {
        (void)d3d8_pe_create_surface(d, NULL, ds_h, 0u, 0u, 0u, w, h,
                                     pp->AutoDepthStencilFormat, D3DUSAGE_DEPTHSTENCIL,
                                     D3DPOOL_DEFAULT, pp->MultiSampleType, &d->auto_ds_surf);
    }
    d->cur_rt = d->bb_surf;
    if (d->cur_rt) d->cur_rt->iface.lpVtbl->AddRef(&d->cur_rt->iface);
    d->cur_ds = d->auto_ds_surf;
    if (d->cur_ds) d->cur_ds->iface.lpVtbl->AddRef(&d->cur_ds->iface);
    d->cur_vs = 0u;
    d->cur_ps = 0u;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_present(IDirect3DDevice8 *This, const RECT *src,
                                             const RECT *dst, HWND wnd, const RGNDATA *dirty) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    (void)wnd;
    (void)dirty;
    p_d3d8_rect_t sr, dr;
    if (src) { sr.left = src->left; sr.top = src->top; sr.right = src->right; sr.bottom = src->bottom; }
    if (dst) { dr.left = dst->left; dr.top = dst->top; dr.right = dst->right; dr.bottom = dst->bottom; }
    return d3d8_pe_hr(D3d8RpcPresent(d->dev_h, src ? &sr : NULL, dst ? &dr : NULL));
}

static HRESULT STDMETHODCALLTYPE dev_get_bb(IDirect3DDevice8 *This, UINT idx,
                                            D3DBACKBUFFER_TYPE type, IDirect3DSurface8 **out) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    (void)type;
    if (!out || idx > 0u || !d->bb_surf) return D3DERR_INVALIDCALL;
    d->bb_surf->iface.lpVtbl->AddRef(&d->bb_surf->iface);
    *out = &d->bb_surf->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_raster(IDirect3DDevice8 *This, D3DRASTER_STATUS *out) {
    (void)This;
    if (!out) return D3DERR_INVALIDCALL;
    out->InVBlank = FALSE;
    out->ScanLine = 0u;
    return D3D_OK;
}

static void STDMETHODCALLTYPE dev_set_gamma(IDirect3DDevice8 *This, DWORD flags,
                                            const D3DGAMMARAMP *ramp) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    (void)flags;
    if (!ramp) return;
    p_d3d8_gamma_ramp_t gr;
    bs_wine_patron_copy(gr.red, ramp->red, sizeof(gr.red));
    bs_wine_patron_copy(gr.green, ramp->green, sizeof(gr.green));
    bs_wine_patron_copy(gr.blue, ramp->blue, sizeof(gr.blue));
    (void)D3d8RpcSetGammaRamp(d->dev_h, &gr);
}

static void STDMETHODCALLTYPE dev_get_gamma(IDirect3DDevice8 *This, D3DGAMMARAMP *out) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!out) return;
    p_d3d8_gamma_ramp_t gr;
    bs_wine_patron_zero(&gr, sizeof(gr));
    if (D3d8RpcGetGammaRamp(d->dev_h, &gr) == P_D3D8_OK) {
        bs_wine_patron_copy(out->red, gr.red, sizeof(out->red));
        bs_wine_patron_copy(out->green, gr.green, sizeof(out->green));
        bs_wine_patron_copy(out->blue, gr.blue, sizeof(out->blue));
    }
}

/* ---- Resource Creation ---- */

static HRESULT STDMETHODCALLTYPE dev_create_tex(IDirect3DDevice8 *This, UINT w, UINT h, UINT lvls,
                                                DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                                IDirect3DTexture8 **out) {
    return d3d8_pe_create_tex((d3d8_pe_dev_t *)This, w, h, lvls, usage, fmt, pool, out);
}

static HRESULT STDMETHODCALLTYPE dev_create_voltex(IDirect3DDevice8 *This, UINT w, UINT h, UINT dep,
                                                   UINT lvls, DWORD usage, D3DFORMAT fmt,
                                                   D3DPOOL pool, IDirect3DVolumeTexture8 **out) {
    return d3d8_pe_create_voltex((d3d8_pe_dev_t *)This, w, h, dep, lvls, usage, fmt, pool, out);
}

static HRESULT STDMETHODCALLTYPE dev_create_cube(IDirect3DDevice8 *This, UINT edge, UINT lvls,
                                                 DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                                 IDirect3DCubeTexture8 **out) {
    return d3d8_pe_create_cube((d3d8_pe_dev_t *)This, edge, lvls, usage, fmt, pool, out);
}

static HRESULT STDMETHODCALLTYPE dev_create_vb(IDirect3DDevice8 *This, UINT len, DWORD usage,
                                               DWORD fvf, D3DPOOL pool,
                                               IDirect3DVertexBuffer8 **out) {
    return d3d8_pe_create_vb((d3d8_pe_dev_t *)This, len, usage, fvf, pool, out);
}

static HRESULT STDMETHODCALLTYPE dev_create_ib(IDirect3DDevice8 *This, UINT len, DWORD usage,
                                               D3DFORMAT fmt, D3DPOOL pool,
                                               IDirect3DIndexBuffer8 **out) {
    return d3d8_pe_create_ib((d3d8_pe_dev_t *)This, len, usage, fmt, pool, out);
}

static HRESULT dev_create_standalone_surf(d3d8_pe_dev_t *d, UINT w, UINT h, D3DFORMAT fmt,
                                          D3DMULTISAMPLE_TYPE msaa, DWORD usage, D3DPOOL pool,
                                          IDirect3DSurface8 **out) {
    if (!out || w == 0u || h == 0u) return D3DERR_INVALIDCALL;
    *out = NULL;
    p_d3d8_tex_desc_t td;
    bs_wine_patron_zero(&td, sizeof(td));
    td.rtype        = P_D3D8_RTYPE_SURFACE;
    td.width        = w;
    td.height       = h;
    td.depth        = 1u;
    td.mip_levels   = 1u;
    td.format       = (uint32_t)fmt;
    td.usage        = (uint32_t)usage;
    td.pool         = (uint32_t)pool;
    td.sample_count = (msaa <= 1u) ? 1u : (uint32_t)msaa;

    uint32_t tex_h = 0u;
    int32_t rc = D3d8RpcTexCreate(d->dev_h, &td, &tex_h);
    if (rc != P_D3D8_OK || tex_h == 0u) return d3d8_pe_hr(rc);

    d3d8_pe_surf_t *s = NULL;
    HRESULT hr = d3d8_pe_create_surface(d, NULL, tex_h, 1u, 0u, 0u, w, h, fmt, usage, pool, msaa, &s);
    if (FAILED(hr)) {
        (void)D3d8RpcTexDestroy(d->dev_h, tex_h);
        return hr;
    }
    *out = &s->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_create_rt(IDirect3DDevice8 *This, UINT w, UINT h,
                                               D3DFORMAT fmt, D3DMULTISAMPLE_TYPE msaa,
                                               WINBOOL lockable, IDirect3DSurface8 **out) {
    (void)lockable;
    return dev_create_standalone_surf((d3d8_pe_dev_t *)This, w, h, fmt, msaa,
                                      D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, out);
}

static HRESULT STDMETHODCALLTYPE dev_create_ds(IDirect3DDevice8 *This, UINT w, UINT h,
                                               D3DFORMAT fmt, D3DMULTISAMPLE_TYPE msaa,
                                               IDirect3DSurface8 **out) {
    return dev_create_standalone_surf((d3d8_pe_dev_t *)This, w, h, fmt, msaa,
                                      D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, out);
}

static HRESULT STDMETHODCALLTYPE dev_create_img(IDirect3DDevice8 *This, UINT w, UINT h,
                                                D3DFORMAT fmt, IDirect3DSurface8 **out) {
    return dev_create_standalone_surf((d3d8_pe_dev_t *)This, w, h, fmt, D3DMULTISAMPLE_NONE,
                                      0u, D3DPOOL_SYSTEMMEM, out);
}

/* ---- Surface / Texture Copies & Render Targets ---- */

static HRESULT STDMETHODCALLTYPE dev_copy_rects(IDirect3DDevice8 *This, IDirect3DSurface8 *src,
                                                const RECT *rects, UINT cnt,
                                                IDirect3DSurface8 *dst, const POINT *pts) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!src || !dst) return D3DERR_INVALIDCALL;
    const d3d8_pe_surf_t *ss = (const d3d8_pe_surf_t *)src;
    const d3d8_pe_surf_t *ds = (const d3d8_pe_surf_t *)dst;
    if (ss->magic != D3D8_PE_MAGIC_SURF || ds->magic != D3D8_PE_MAGIC_SURF) {
        return D3DERR_INVALIDCALL;
    }
    if (cnt == 0u || !rects) {
        return d3d8_pe_hr(D3d8RpcTexCopy(d->dev_h, ss->tex_h, ss->mip, ss->slice, NULL,
                                         ds->tex_h, ds->mip, ds->slice, 0u, 0u, 0u));
    }
    for (UINT i = 0u; i < cnt; i++) {
        p_d3d8_box_t sb = {
            (uint32_t)rects[i].left, (uint32_t)rects[i].top,
            (uint32_t)rects[i].right, (uint32_t)rects[i].bottom, 0u, 1u
        };
        uint32_t dx = pts ? (uint32_t)pts[i].x : (uint32_t)rects[i].left;
        uint32_t dy = pts ? (uint32_t)pts[i].y : (uint32_t)rects[i].top;
        int32_t rc = D3d8RpcTexCopy(d->dev_h, ss->tex_h, ss->mip, ss->slice, &sb,
                                    ds->tex_h, ds->mip, ds->slice, dx, dy, 0u);
        if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
    }
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_update_tex(IDirect3DDevice8 *This, IDirect3DBaseTexture8 *src,
                                                IDirect3DBaseTexture8 *dst) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    uint32_t sh = 0u, sl = 0u, ss = 0u, dh = 0u, dl = 0u, ds = 0u;
    d3d8_pe_tex_extract_meta(src, &sh, &sl, &ss);
    d3d8_pe_tex_extract_meta(dst, &dh, &dl, &ds);
    if (sh == 0u || dh == 0u || ss != ds) return D3DERR_INVALIDCALL;
    uint32_t mips = (sl < dl) ? sl : dl;
    for (uint32_t slice = 0u; slice < ss; slice++) {
        for (uint32_t mip = 0u; mip < mips; mip++) {
            int32_t rc = D3d8RpcTexCopy(d->dev_h, sh, mip, slice, NULL, dh, mip, slice, 0u, 0u, 0u);
            if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
        }
    }
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_front_buf(IDirect3DDevice8 *This,
                                                   IDirect3DSurface8 *dst) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!dst || !d->bb_surf) return D3DERR_INVALIDCALL;
    return dev_copy_rects(This, &d->bb_surf->iface, NULL, 0u, dst, NULL);
}

static HRESULT STDMETHODCALLTYPE dev_set_rt(IDirect3DDevice8 *This, IDirect3DSurface8 *rt,
                                            IDirect3DSurface8 *ds) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    d3d8_pe_surf_t *nrt = rt ? (d3d8_pe_surf_t *)rt : d->cur_rt;
    d3d8_pe_surf_t *nds = (d3d8_pe_surf_t *)ds;
    if (nrt && nrt->magic != D3D8_PE_MAGIC_SURF) return D3DERR_INVALIDCALL;
    if (nds && nds->magic != D3D8_PE_MAGIC_SURF) return D3DERR_INVALIDCALL;

    if (nrt) nrt->iface.lpVtbl->AddRef(&nrt->iface);
    if (d->cur_rt) d->cur_rt->iface.lpVtbl->Release(&d->cur_rt->iface);
    d->cur_rt = nrt;

    if (nds) nds->iface.lpVtbl->AddRef(&nds->iface);
    if (d->cur_ds) d->cur_ds->iface.lpVtbl->Release(&d->cur_ds->iface);
    d->cur_ds = nds;

    D3d8RpcSetRenderTarget(d->dev_h, nrt ? nrt->tex_h : 0u, nds ? nds->tex_h : 0u);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_rt(IDirect3DDevice8 *This, IDirect3DSurface8 **out) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!out || !d->cur_rt) return D3DERR_INVALIDCALL;
    d->cur_rt->iface.lpVtbl->AddRef(&d->cur_rt->iface);
    *out = &d->cur_rt->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_ds(IDirect3DDevice8 *This, IDirect3DSurface8 **out) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!out) return D3DERR_INVALIDCALL;
    *out = NULL;
    if (!d->cur_ds) return D3DERR_NOTFOUND;
    d->cur_ds->iface.lpVtbl->AddRef(&d->cur_ds->iface);
    *out = &d->cur_ds->iface;
    return D3D_OK;
}

/* ---- Scene, Clear, Transforms, Viewport, Material, Lights, Clip, Render State ---- */

static HRESULT STDMETHODCALLTYPE dev_begin_scene(IDirect3DDevice8 *This) {
    D3d8RpcBeginScene(((d3d8_pe_dev_t *)This)->dev_h);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_end_scene(IDirect3DDevice8 *This) {
    D3d8RpcEndScene(((d3d8_pe_dev_t *)This)->dev_h);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_clear(IDirect3DDevice8 *This, DWORD cnt, const D3DRECT *rects,
                                           DWORD flags, D3DCOLOR color, float z, DWORD stencil) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (cnt == 0u || !rects) {
        D3d8RpcClearFull(d->dev_h, (uint32_t)flags, (uint32_t)color, z, (uint32_t)stencil);
        return D3D_OK;
    }
    return d3d8_pe_hr(D3d8RpcClearRects(d->dev_h, (uint32_t)cnt, rects, (uint32_t)flags,
                                        (uint32_t)color, z, (uint32_t)stencil));
}

static HRESULT STDMETHODCALLTYPE dev_set_xform(IDirect3DDevice8 *This, D3DTRANSFORMSTATETYPE st,
                                               const D3DMATRIX *m) {
    if (!m) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcSetTransform(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)st, m));
}

static HRESULT STDMETHODCALLTYPE dev_get_xform(IDirect3DDevice8 *This, D3DTRANSFORMSTATETYPE st,
                                               D3DMATRIX *m) {
    if (!m) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcGetTransform(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)st, m));
}

static HRESULT STDMETHODCALLTYPE dev_mul_xform(IDirect3DDevice8 *This, D3DTRANSFORMSTATETYPE st,
                                               const D3DMATRIX *m) {
    if (!m) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcMultiplyTransform(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)st, m));
}

static HRESULT STDMETHODCALLTYPE dev_set_vp(IDirect3DDevice8 *This, const D3DVIEWPORT8 *vp) {
    if (!vp) return D3DERR_INVALIDCALL;
    D3d8RpcSetViewport(((d3d8_pe_dev_t *)This)->dev_h, vp->X, vp->Y, vp->Width, vp->Height,
                       vp->MinZ, vp->MaxZ);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_vp(IDirect3DDevice8 *This, D3DVIEWPORT8 *vp) {
    if (!vp) return D3DERR_INVALIDCALL;
    p_d3d8_viewport_t p;
    bs_wine_patron_zero(&p, sizeof(p));
    int32_t rc = D3d8RpcGetViewport(((d3d8_pe_dev_t *)This)->dev_h, &p);
    if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
    vp->X      = p.x;
    vp->Y      = p.y;
    vp->Width  = p.width;
    vp->Height = p.height;
    vp->MinZ   = p.min_z;
    vp->MaxZ   = p.max_z;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_set_mat(IDirect3DDevice8 *This, const D3DMATERIAL8 *m) {
    if (!m) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcSetMaterial(((d3d8_pe_dev_t *)This)->dev_h, m));
}

static HRESULT STDMETHODCALLTYPE dev_get_mat(IDirect3DDevice8 *This, D3DMATERIAL8 *m) {
    if (!m) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcGetMaterial(((d3d8_pe_dev_t *)This)->dev_h, m));
}

static HRESULT STDMETHODCALLTYPE dev_set_light(IDirect3DDevice8 *This, DWORD idx,
                                               const D3DLIGHT8 *l) {
    if (!l) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcSetLight(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)idx, l));
}

static HRESULT STDMETHODCALLTYPE dev_get_light(IDirect3DDevice8 *This, DWORD idx, D3DLIGHT8 *l) {
    if (!l) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcGetLight(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)idx, l));
}

static HRESULT STDMETHODCALLTYPE dev_light_en(IDirect3DDevice8 *This, DWORD idx, WINBOOL en) {
    D3d8RpcLightEnable(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)idx, en ? 1u : 0u);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_light_en(IDirect3DDevice8 *This, DWORD idx, WINBOOL *en) {
    if (!en) return D3DERR_INVALIDCALL;
    uint32_t v = 0u;
    int32_t rc = D3d8RpcGetLightEnable(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)idx, &v);
    if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
    *en = v ? TRUE : FALSE;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_set_clip_plane(IDirect3DDevice8 *This, DWORD idx,
                                                    const float *plane) {
    if (!plane || idx >= P_D3D8_MAX_CLIP_PLANES) return D3DERR_INVALIDCALL;
    D3d8RpcSetClipPlane(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)idx,
                        plane[0], plane[1], plane[2], plane[3]);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_clip_plane(IDirect3DDevice8 *This, DWORD idx,
                                                    float *plane) {
    if (!plane || idx >= P_D3D8_MAX_CLIP_PLANES) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcGetClipPlane(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)idx, plane));
}

static HRESULT STDMETHODCALLTYPE dev_set_rs(IDirect3DDevice8 *This, D3DRENDERSTATETYPE st,
                                            DWORD val) {
    D3d8RpcSetRenderState(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)st, (uint32_t)val);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_rs(IDirect3DDevice8 *This, D3DRENDERSTATETYPE st,
                                            DWORD *val) {
    if (!val) return D3DERR_INVALIDCALL;
    uint32_t v = 0u;
    int32_t rc = D3d8RpcGetRenderState(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)st, &v);
    if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
    *val = (DWORD)v;
    return D3D_OK;
}

/* ---- State Blocks ---- */

static HRESULT STDMETHODCALLTYPE dev_sb_begin(IDirect3DDevice8 *This) {
    D3d8RpcSbBegin(((d3d8_pe_dev_t *)This)->dev_h);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_sb_end(IDirect3DDevice8 *This, DWORD *tok) {
    if (!tok) return D3DERR_INVALIDCALL;
    uint32_t h = 0u;
    int32_t rc = D3d8RpcSbEnd(((d3d8_pe_dev_t *)This)->dev_h, &h);
    if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
    *tok = (DWORD)h;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_sb_apply(IDirect3DDevice8 *This, DWORD tok) {
    D3d8RpcSbApply(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)tok);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_sb_capture(IDirect3DDevice8 *This, DWORD tok) {
    D3d8RpcSbCapture(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)tok);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_sb_delete(IDirect3DDevice8 *This, DWORD tok) {
    D3d8RpcSbDelete(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)tok);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_sb_create(IDirect3DDevice8 *This, D3DSTATEBLOCKTYPE type,
                                               DWORD *tok) {
    if (!tok) return D3DERR_INVALIDCALL;
    uint32_t h = 0u;
    int32_t rc = D3d8RpcSbCreate(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)type, &h);
    if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
    *tok = (DWORD)h;
    return D3D_OK;
}

/* ---- Clip Status, Textures, TSS, Validate, Palettes ---- */

static HRESULT STDMETHODCALLTYPE dev_set_clip_st(IDirect3DDevice8 *This,
                                                 const D3DCLIPSTATUS8 *st) {
    if (!st) return D3DERR_INVALIDCALL;
    D3d8RpcSetClipStatus(((d3d8_pe_dev_t *)This)->dev_h,
                         (uint32_t)st->ClipUnion, (uint32_t)st->ClipIntersection);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_clip_st(IDirect3DDevice8 *This, D3DCLIPSTATUS8 *st) {
    if (!st) return D3DERR_INVALIDCALL;
    uint32_t u = 0u, n = 0u;
    int32_t rc = D3d8RpcGetClipStatus(((d3d8_pe_dev_t *)This)->dev_h, &u, &n);
    if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
    st->ClipUnion        = (DWORD)u;
    st->ClipIntersection = (DWORD)n;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_tex(IDirect3DDevice8 *This, DWORD stage,
                                             IDirect3DBaseTexture8 **out) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!out || stage >= P_D3D8_MAX_STAGES) return D3DERR_INVALIDCALL;
    *out = d->cur_tex[stage];
    if (*out) (*out)->lpVtbl->AddRef(*out);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_set_tex(IDirect3DDevice8 *This, DWORD stage,
                                             IDirect3DBaseTexture8 *tex) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (stage >= P_D3D8_MAX_STAGES) return D3DERR_INVALIDCALL;
    uint32_t tex_h = d3d8_pe_tex_extract_handle(tex);
    if (tex) tex->lpVtbl->AddRef(tex);
    if (d->cur_tex[stage]) d->cur_tex[stage]->lpVtbl->Release(d->cur_tex[stage]);
    d->cur_tex[stage] = tex;
    D3d8RpcSetTexture(d->dev_h, (uint32_t)stage, tex_h);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_tss(IDirect3DDevice8 *This, DWORD stage,
                                             D3DTEXTURESTAGESTATETYPE type, DWORD *val) {
    if (!val) return D3DERR_INVALIDCALL;
    uint32_t v = 0u;
    int32_t rc = D3d8RpcGetTss(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)stage, (uint32_t)type, &v);
    if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
    *val = (DWORD)v;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_set_tss(IDirect3DDevice8 *This, DWORD stage,
                                             D3DTEXTURESTAGESTATETYPE type, DWORD val) {
    D3d8RpcSetTss(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)stage, (uint32_t)type, (uint32_t)val);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_validate_dev(IDirect3DDevice8 *This, DWORD *passes) {
    (void)This;
    if (passes) *passes = 1u;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_info(IDirect3DDevice8 *This, DWORD id, void *data,
                                              DWORD sz) {
    (void)This;
    (void)id;
    (void)data;
    (void)sz;
    return S_FALSE;
}

static HRESULT STDMETHODCALLTYPE dev_set_pal(IDirect3DDevice8 *This, UINT num,
                                             const PALETTEENTRY *entries) {
    if (!entries) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcPaletteSet(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)num, entries));
}

static HRESULT STDMETHODCALLTYPE dev_get_pal(IDirect3DDevice8 *This, UINT num,
                                             PALETTEENTRY *entries) {
    if (!entries) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcPaletteGet(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)num, entries));
}

static HRESULT STDMETHODCALLTYPE dev_set_cur_pal(IDirect3DDevice8 *This, UINT num) {
    D3d8RpcPaletteSetCurrent(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)num);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_cur_pal(IDirect3DDevice8 *This, UINT *num) {
    if (!num) return D3DERR_INVALIDCALL;
    uint32_t n = 0u;
    int32_t rc = D3d8RpcPaletteGetCurrent(((d3d8_pe_dev_t *)This)->dev_h, &n);
    if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
    *num = (UINT)n;
    return D3D_OK;
}

/* ---- Draws & ProcessVertices ---- */

static HRESULT STDMETHODCALLTYPE dev_draw_prim(IDirect3DDevice8 *This, D3DPRIMITIVETYPE pt,
                                               UINT start_vtx, UINT prim_cnt) {
    D3d8RpcDrawPrim(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)pt, start_vtx, prim_cnt);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_draw_idx_prim(IDirect3DDevice8 *This, D3DPRIMITIVETYPE pt,
                                                   UINT min_idx, UINT num_v, UINT start_idx,
                                                   UINT prim_cnt) {
    D3d8RpcDrawIndexedPrim(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)pt, min_idx, num_v,
                           start_idx, prim_cnt);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_draw_prim_up(IDirect3DDevice8 *This, D3DPRIMITIVETYPE pt,
                                                  UINT prim_cnt, const void *data, UINT stride) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (d->cur_vb[0]) {
        d->cur_vb[0]->iface.lpVtbl->Release(&d->cur_vb[0]->iface);
        d->cur_vb[0]        = NULL;
        d->cur_vb_stride[0] = 0u;
    }
    return d3d8_pe_hr(D3d8RpcDrawPrimUp(d->dev_h, (uint32_t)pt, prim_cnt, data, stride));
}

static HRESULT STDMETHODCALLTYPE dev_draw_idx_prim_up(IDirect3DDevice8 *This, D3DPRIMITIVETYPE pt,
                                                      UINT min_v, UINT v_cnt, UINT prim_cnt,
                                                      const void *idx_data, D3DFORMAT idx_fmt,
                                                      const void *vtx_data, UINT stride) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (d->cur_vb[0]) {
        d->cur_vb[0]->iface.lpVtbl->Release(&d->cur_vb[0]->iface);
        d->cur_vb[0]        = NULL;
        d->cur_vb_stride[0] = 0u;
    }
    if (d->cur_ib) {
        d->cur_ib->iface.lpVtbl->Release(&d->cur_ib->iface);
        d->cur_ib       = NULL;
        d->cur_base_vtx = 0u;
    }
    return d3d8_pe_hr(D3d8RpcDrawIndexedPrimUp(d->dev_h, (uint32_t)pt, min_v, v_cnt, prim_cnt,
                                               idx_data, (uint32_t)idx_fmt, vtx_data, stride));
}

static HRESULT STDMETHODCALLTYPE dev_process_verts(IDirect3DDevice8 *This, UINT src_start,
                                                   UINT dst_idx, UINT vtx_cnt,
                                                   IDirect3DVertexBuffer8 *dst_vb, DWORD flags) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!dst_vb) return D3DERR_INVALIDCALL;
    d3d8_pe_vb_t *vb = (d3d8_pe_vb_t *)dst_vb;
    if (vb->magic != D3D8_PE_MAGIC_VB) return D3DERR_INVALIDCALL;
    int32_t rc = D3d8RpcProcessVertices(d->dev_h, src_start, dst_idx, vtx_cnt,
                                        vb->buf_h, (uint32_t)flags);
    if (rc == P_D3D8_OK) vb->host_dirty = 1u;
    return d3d8_pe_hr(rc);
}

/* ---- Vertex Shaders, Streams, Indices, Pixel Shaders & Patches ---- */

static HRESULT STDMETHODCALLTYPE dev_create_vs(IDirect3DDevice8 *This, const DWORD *decl,
                                               const DWORD *func, DWORD *out_h, DWORD usage) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    (void)usage;
    if (!decl || !out_h) return D3DERR_INVALIDCALL;
    *out_h = 0u;

    uint32_t decl_dw = d3d8_pe_count_vs_decl(decl);
    uint32_t func_dw = func ? d3d8_pe_count_sm1_func(func) : 0u;
    if (decl_dw == 0u || (func && func_dw == 0u)) return D3DERR_INVALIDCALL;

    uint32_t host_h = 0u;
    int32_t rc = D3d8RpcVsCreate(d->dev_h, decl, decl_dw, func, func_dw, &host_h);
    if (rc != P_D3D8_OK || host_h == 0u) return d3d8_pe_hr(rc);

    /* Bit 0 set distinguishes programmable/custom VS handles from FVF codes (D3DFVF_RESERVED0). */
    uint32_t guest_h = (host_h << 1u) | 1u;
    d3d8_pe_shader_rec_t *rec = dev_alloc_shader_rec(d);
    if (rec) {
        bs_wine_patron_zero(rec, sizeof(*rec));
        rec->guest_h     = guest_h;
        rec->host_h      = host_h;
        rec->is_ps       = 0u;
        rec->in_use      = 1u;
        rec->decl        = (uint32_t *)bs_wine_patron_calloc(decl_dw, sizeof(uint32_t));
        rec->decl_dwords = rec->decl ? decl_dw : 0u;
        if (rec->decl) bs_wine_patron_copy(rec->decl, decl, (size_t)decl_dw * 4u);
        if (func && func_dw > 0u) {
            rec->func        = (uint32_t *)bs_wine_patron_calloc(func_dw, sizeof(uint32_t));
            rec->func_dwords = rec->func ? func_dw : 0u;
            if (rec->func) bs_wine_patron_copy(rec->func, func, (size_t)func_dw * 4u);
        }
    }
    *out_h = (DWORD)guest_h;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_set_vs(IDirect3DDevice8 *This, DWORD handle) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    d->cur_vs = (uint32_t)handle;
    if ((handle & 1u) != 0u) {
        D3d8RpcSetVertexShader(d->dev_h, (uint32_t)handle >> 1u, 1u);
    } else {
        D3d8RpcSetVertexShader(d->dev_h, (uint32_t)handle, 0u);
    }
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_vs(IDirect3DDevice8 *This, DWORD *out_h) {
    if (!out_h) return D3DERR_INVALIDCALL;
    *out_h = (DWORD)((d3d8_pe_dev_t *)This)->cur_vs;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_del_vs(IDirect3DDevice8 *This, DWORD handle) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if ((handle & 1u) == 0u) return D3DERR_INVALIDCALL;
    d3d8_pe_shader_rec_t *rec = dev_find_shader(d, (uint32_t)handle, 0u);
    if (rec) {
        bs_wine_patron_free(rec->decl);
        bs_wine_patron_free(rec->func);
        bs_wine_patron_zero(rec, sizeof(*rec));
    }
    if (d->cur_vs == (uint32_t)handle) d->cur_vs = 0u;
    return d3d8_pe_hr(D3d8RpcVsDestroy(d->dev_h, (uint32_t)handle >> 1u));
}

static HRESULT STDMETHODCALLTYPE dev_set_vs_const(IDirect3DDevice8 *This, DWORD reg,
                                                  const void *data, DWORD cnt) {
    if (!data && cnt > 0u) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcSetVsConst(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)reg,
                                        data, (uint32_t)cnt));
}

static HRESULT STDMETHODCALLTYPE dev_get_vs_const(IDirect3DDevice8 *This, DWORD reg,
                                                  void *data, DWORD cnt) {
    if (!data && cnt > 0u) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcGetVsConst(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)reg,
                                        data, (uint32_t)cnt));
}

static HRESULT STDMETHODCALLTYPE dev_get_vs_decl(IDirect3DDevice8 *This, DWORD handle,
                                                 void *data, DWORD *size) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!size) return D3DERR_INVALIDCALL;
    d3d8_pe_shader_rec_t *rec = dev_find_shader(d, (uint32_t)handle, 0u);
    if (!rec || !rec->decl) return D3DERR_INVALIDCALL;
    DWORD need = (DWORD)(rec->decl_dwords * 4u);
    if (!data) { *size = need; return D3D_OK; }
    if (*size < need) { *size = need; return D3DERR_MOREDATA; }
    bs_wine_patron_copy(data, rec->decl, (size_t)need);
    *size = need;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_vs_func(IDirect3DDevice8 *This, DWORD handle,
                                                 void *data, DWORD *size) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!size) return D3DERR_INVALIDCALL;
    d3d8_pe_shader_rec_t *rec = dev_find_shader(d, (uint32_t)handle, 0u);
    if (!rec) return D3DERR_INVALIDCALL;
    DWORD need = (DWORD)(rec->func_dwords * 4u);
    if (!data) { *size = need; return D3D_OK; }
    if (*size < need) { *size = need; return D3DERR_MOREDATA; }
    if (need > 0u && rec->func) bs_wine_patron_copy(data, rec->func, (size_t)need);
    *size = need;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_set_stream(IDirect3DDevice8 *This, UINT stream,
                                                IDirect3DVertexBuffer8 *vb, UINT stride) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (stream >= P_D3D8_MAX_STREAMS) return D3DERR_INVALIDCALL;
    d3d8_pe_vb_t *nvb = (d3d8_pe_vb_t *)vb;
    if (nvb && nvb->magic != D3D8_PE_MAGIC_VB) return D3DERR_INVALIDCALL;
    if (nvb) nvb->iface.lpVtbl->AddRef(&nvb->iface);
    if (d->cur_vb[stream]) d->cur_vb[stream]->iface.lpVtbl->Release(&d->cur_vb[stream]->iface);
    d->cur_vb[stream]        = nvb;
    d->cur_vb_stride[stream] = nvb ? stride : 0u;
    D3d8RpcSetStreamSource(d->dev_h, stream, nvb ? nvb->buf_h : 0u, nvb ? stride : 0u);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_stream(IDirect3DDevice8 *This, UINT stream,
                                                IDirect3DVertexBuffer8 **out_vb, UINT *out_stride) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (stream >= P_D3D8_MAX_STREAMS || !out_vb) return D3DERR_INVALIDCALL;
    *out_vb = d->cur_vb[stream] ? &d->cur_vb[stream]->iface : NULL;
    if (*out_vb) (*out_vb)->lpVtbl->AddRef(*out_vb);
    if (out_stride) *out_stride = d->cur_vb_stride[stream];
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_set_indices(IDirect3DDevice8 *This, IDirect3DIndexBuffer8 *ib,
                                                 UINT base_vtx) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    d3d8_pe_ib_t *nib = (d3d8_pe_ib_t *)ib;
    if (nib && nib->magic != D3D8_PE_MAGIC_IB) return D3DERR_INVALIDCALL;
    if (nib) nib->iface.lpVtbl->AddRef(&nib->iface);
    if (d->cur_ib) d->cur_ib->iface.lpVtbl->Release(&d->cur_ib->iface);
    d->cur_ib       = nib;
    d->cur_base_vtx = base_vtx;
    D3d8RpcSetIndices(d->dev_h, nib ? nib->buf_h : 0u, base_vtx);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_indices(IDirect3DDevice8 *This,
                                                 IDirect3DIndexBuffer8 **out_ib, UINT *out_base) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!out_ib) return D3DERR_INVALIDCALL;
    *out_ib = d->cur_ib ? &d->cur_ib->iface : NULL;
    if (*out_ib) (*out_ib)->lpVtbl->AddRef(*out_ib);
    if (out_base) *out_base = d->cur_base_vtx;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_create_ps(IDirect3DDevice8 *This, const DWORD *func,
                                               DWORD *out_h) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!func || !out_h) return D3DERR_INVALIDCALL;
    *out_h = 0u;
    uint32_t func_dw = d3d8_pe_count_sm1_func(func);
    if (func_dw == 0u) return D3DERR_INVALIDCALL;

    uint32_t ps_h = 0u;
    int32_t rc = D3d8RpcPsCreate(d->dev_h, func, func_dw, &ps_h);
    if (rc != P_D3D8_OK || ps_h == 0u) return d3d8_pe_hr(rc);

    d3d8_pe_shader_rec_t *rec = dev_alloc_shader_rec(d);
    if (rec) {
        bs_wine_patron_zero(rec, sizeof(*rec));
        rec->guest_h     = ps_h;
        rec->host_h      = ps_h;
        rec->is_ps       = 1u;
        rec->in_use      = 1u;
        rec->func        = (uint32_t *)bs_wine_patron_calloc(func_dw, sizeof(uint32_t));
        rec->func_dwords = rec->func ? func_dw : 0u;
        if (rec->func) bs_wine_patron_copy(rec->func, func, (size_t)func_dw * 4u);
    }
    *out_h = (DWORD)ps_h;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_set_ps(IDirect3DDevice8 *This, DWORD handle) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    d->cur_ps = (uint32_t)handle;
    D3d8RpcSetPixelShader(d->dev_h, (uint32_t)handle);
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_get_ps(IDirect3DDevice8 *This, DWORD *out_h) {
    if (!out_h) return D3DERR_INVALIDCALL;
    *out_h = (DWORD)((d3d8_pe_dev_t *)This)->cur_ps;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_del_ps(IDirect3DDevice8 *This, DWORD handle) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    d3d8_pe_shader_rec_t *rec = dev_find_shader(d, (uint32_t)handle, 1u);
    if (rec) {
        bs_wine_patron_free(rec->func);
        bs_wine_patron_zero(rec, sizeof(*rec));
    }
    if (d->cur_ps == (uint32_t)handle) d->cur_ps = 0u;
    return d3d8_pe_hr(D3d8RpcPsDestroy(d->dev_h, (uint32_t)handle));
}

static HRESULT STDMETHODCALLTYPE dev_set_ps_const(IDirect3DDevice8 *This, DWORD reg,
                                                  const void *data, DWORD cnt) {
    if (!data && cnt > 0u) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcSetPsConst(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)reg,
                                        data, (uint32_t)cnt));
}

static HRESULT STDMETHODCALLTYPE dev_get_ps_const(IDirect3DDevice8 *This, DWORD reg,
                                                  void *data, DWORD cnt) {
    if (!data && cnt > 0u) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcGetPsConst(((d3d8_pe_dev_t *)This)->dev_h, (uint32_t)reg,
                                        data, (uint32_t)cnt));
}

static HRESULT STDMETHODCALLTYPE dev_get_ps_func(IDirect3DDevice8 *This, DWORD handle,
                                                 void *data, DWORD *size) {
    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)This;
    if (!size) return D3DERR_INVALIDCALL;
    d3d8_pe_shader_rec_t *rec = dev_find_shader(d, (uint32_t)handle, 1u);
    if (!rec || !rec->func) return D3DERR_INVALIDCALL;
    DWORD need = (DWORD)(rec->func_dwords * 4u);
    if (!data) { *size = need; return D3D_OK; }
    if (*size < need) { *size = need; return D3DERR_MOREDATA; }
    bs_wine_patron_copy(data, rec->func, (size_t)need);
    *size = need;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE dev_draw_rect_patch(IDirect3DDevice8 *This, UINT handle,
                                                     const float *segs,
                                                     const D3DRECTPATCH_INFO *info) {
    if (!segs) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcDrawRectPatch(((d3d8_pe_dev_t *)This)->dev_h, handle, segs, info));
}

static HRESULT STDMETHODCALLTYPE dev_draw_tri_patch(IDirect3DDevice8 *This, UINT handle,
                                                    const float *segs,
                                                    const D3DTRIPATCH_INFO *info) {
    if (!segs) return D3DERR_INVALIDCALL;
    return d3d8_pe_hr(D3d8RpcDrawTriPatch(((d3d8_pe_dev_t *)This)->dev_h, handle, segs, info));
}

static HRESULT STDMETHODCALLTYPE dev_del_patch(IDirect3DDevice8 *This, UINT handle) {
    D3d8RpcDeletePatch(((d3d8_pe_dev_t *)This)->dev_h, handle);
    return D3D_OK;
}

static const IDirect3DDevice8Vtbl kDevVtbl = {
    .QueryInterface              = dev_qi,
    .AddRef                      = dev_addref,
    .Release                     = dev_release,
    .TestCooperativeLevel        = dev_test_coop,
    .GetAvailableTextureMem      = dev_avail_tex_mem,
    .ResourceManagerDiscardBytes = dev_discard_bytes,
    .GetDirect3D                 = dev_get_d3d,
    .GetDeviceCaps               = dev_get_caps,
    .GetDisplayMode              = dev_get_disp_mode,
    .GetCreationParameters       = dev_get_creation_params,
    .SetCursorProperties         = dev_set_cursor_props,
    .SetCursorPosition           = dev_set_cursor_pos,
    .ShowCursor                  = dev_show_cursor,
    .CreateAdditionalSwapChain   = dev_create_sc,
    .Reset                       = dev_reset,
    .Present                     = dev_present,
    .GetBackBuffer               = dev_get_bb,
    .GetRasterStatus             = dev_get_raster,
    .SetGammaRamp                = dev_set_gamma,
    .GetGammaRamp                = dev_get_gamma,
    .CreateTexture               = dev_create_tex,
    .CreateVolumeTexture         = dev_create_voltex,
    .CreateCubeTexture           = dev_create_cube,
    .CreateVertexBuffer          = dev_create_vb,
    .CreateIndexBuffer           = dev_create_ib,
    .CreateRenderTarget          = dev_create_rt,
    .CreateDepthStencilSurface   = dev_create_ds,
    .CreateImageSurface          = dev_create_img,
    .CopyRects                   = dev_copy_rects,
    .UpdateTexture               = dev_update_tex,
    .GetFrontBuffer              = dev_get_front_buf,
    .SetRenderTarget             = dev_set_rt,
    .GetRenderTarget             = dev_get_rt,
    .GetDepthStencilSurface      = dev_get_ds,
    .BeginScene                  = dev_begin_scene,
    .EndScene                    = dev_end_scene,
    .Clear                       = dev_clear,
    .SetTransform                = dev_set_xform,
    .GetTransform                = dev_get_xform,
    .MultiplyTransform           = dev_mul_xform,
    .SetViewport                 = dev_set_vp,
    .GetViewport                 = dev_get_vp,
    .SetMaterial                 = dev_set_mat,
    .GetMaterial                 = dev_get_mat,
    .SetLight                    = dev_set_light,
    .GetLight                    = dev_get_light,
    .LightEnable                 = dev_light_en,
    .GetLightEnable              = dev_get_light_en,
    .SetClipPlane                = dev_set_clip_plane,
    .GetClipPlane                = dev_get_clip_plane,
    .SetRenderState              = dev_set_rs,
    .GetRenderState              = dev_get_rs,
    .BeginStateBlock             = dev_sb_begin,
    .EndStateBlock               = dev_sb_end,
    .ApplyStateBlock             = dev_sb_apply,
    .CaptureStateBlock           = dev_sb_capture,
    .DeleteStateBlock            = dev_sb_delete,
    .CreateStateBlock            = dev_sb_create,
    .SetClipStatus               = dev_set_clip_st,
    .GetClipStatus               = dev_get_clip_st,
    .GetTexture                  = dev_get_tex,
    .SetTexture                  = dev_set_tex,
    .GetTextureStageState        = dev_get_tss,
    .SetTextureStageState        = dev_set_tss,
    .ValidateDevice              = dev_validate_dev,
    .GetInfo                     = dev_get_info,
    .SetPaletteEntries           = dev_set_pal,
    .GetPaletteEntries           = dev_get_pal,
    .SetCurrentTexturePalette    = dev_set_cur_pal,
    .GetCurrentTexturePalette    = dev_get_cur_pal,
    .DrawPrimitive               = dev_draw_prim,
    .DrawIndexedPrimitive        = dev_draw_idx_prim,
    .DrawPrimitiveUP             = dev_draw_prim_up,
    .DrawIndexedPrimitiveUP      = dev_draw_idx_prim_up,
    .ProcessVertices             = dev_process_verts,
    .CreateVertexShader          = dev_create_vs,
    .SetVertexShader             = dev_set_vs,
    .GetVertexShader             = dev_get_vs,
    .DeleteVertexShader          = dev_del_vs,
    .SetVertexShaderConstant     = dev_set_vs_const,
    .GetVertexShaderConstant     = dev_get_vs_const,
    .GetVertexShaderDeclaration  = dev_get_vs_decl,
    .GetVertexShaderFunction     = dev_get_vs_func,
    .SetStreamSource             = dev_set_stream,
    .GetStreamSource             = dev_get_stream,
    .SetIndices                  = dev_set_indices,
    .GetIndices                  = dev_get_indices,
    .CreatePixelShader           = dev_create_ps,
    .SetPixelShader              = dev_set_ps,
    .GetPixelShader              = dev_get_ps,
    .DeletePixelShader           = dev_del_ps,
    .SetPixelShaderConstant      = dev_set_ps_const,
    .GetPixelShaderConstant      = dev_get_ps_const,
    .GetPixelShaderFunction      = dev_get_ps_func,
    .DrawRectPatch               = dev_draw_rect_patch,
    .DrawTriPatch                = dev_draw_tri_patch,
    .DeletePatch                 = dev_del_patch,
};

HRESULT d3d8_pe_create_device(d3d8_pe_d3d_t *d3d, UINT adapter, D3DDEVTYPE dev_type,
                              HWND focus_wnd, DWORD behavior_flags,
                              D3DPRESENT_PARAMETERS *pp, IDirect3DDevice8 **out_dev) {
    p_d3d8_present_params_t norm;
    d3d8_pe_pack_pp(&norm, pp, behavior_flags);

    uint32_t dev_h = 0u, bb_h = 0u, ds_h = 0u;
    int32_t rc = D3d8RpcDeviceCreate(&norm, &dev_h, &bb_h, &ds_h);
    if (rc != P_D3D8_OK || dev_h == 0u) return d3d8_pe_hr(rc);

    d3d8_pe_dev_t *d = (d3d8_pe_dev_t *)bs_wine_patron_calloc(1u, sizeof(*d));
    if (!d) {
        (void)D3d8RpcDeviceDestroy(dev_h);
        return E_OUTOFMEMORY;
    }
    d->iface.lpVtbl   = &kDevVtbl;
    d->refcount       = 1;
    d->magic          = D3D8_PE_MAGIC_DEV;
    d->d3d            = d3d;
    d->dev_h          = dev_h;
    d->adapter        = adapter;
    d->dev_type       = dev_type;
    d->focus_wnd      = focus_wnd;
    d->behavior_flags = behavior_flags;
    d->pp             = *pp;
    d3d->iface.lpVtbl->AddRef(&d3d->iface);

    uint32_t w = pp->BackBufferWidth  ? pp->BackBufferWidth  : 640u;
    uint32_t h = pp->BackBufferHeight ? pp->BackBufferHeight : 480u;
    D3DFORMAT bf = (pp->BackBufferFormat != D3DFMT_UNKNOWN) ? pp->BackBufferFormat : D3DFMT_X8R8G8B8;

    if (d3d8_pe_create_surface(d, NULL, bb_h, 0u, 0u, 0u, w, h, bf, D3DUSAGE_RENDERTARGET,
                               D3DPOOL_DEFAULT, pp->MultiSampleType, &d->bb_surf) != D3D_OK) {
        (void)dev_release(&d->iface);
        return E_OUTOFMEMORY;
    }
    if (pp->EnableAutoDepthStencil && ds_h != 0u) {
        if (d3d8_pe_create_surface(d, NULL, ds_h, 0u, 0u, 0u, w, h, pp->AutoDepthStencilFormat,
                                   D3DUSAGE_DEPTHSTENCIL, D3DPOOL_DEFAULT, pp->MultiSampleType,
                                   &d->auto_ds_surf) != D3D_OK) {
            (void)dev_release(&d->iface);
            return E_OUTOFMEMORY;
        }
    }
    d->cur_rt = d->bb_surf;
    d->cur_rt->iface.lpVtbl->AddRef(&d->cur_rt->iface);
    if (d->auto_ds_surf) {
        d->cur_ds = d->auto_ds_surf;
        d->cur_ds->iface.lpVtbl->AddRef(&d->cur_ds->iface);
    }
    *out_dev = &d->iface;
    return D3D_OK;
}
