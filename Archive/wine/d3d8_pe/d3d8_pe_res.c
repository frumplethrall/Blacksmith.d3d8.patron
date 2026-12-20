/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_res.c
 * Pure-C23 COM implementations for Direct3D 8.1 resources and swapchains:
 *   IDirect3DVertexBuffer8, IDirect3DIndexBuffer8, IDirect3DSurface8,
 *   IDirect3DTexture8, IDirect3DCubeTexture8, IDirect3DVolumeTexture8,
 *   IDirect3DVolume8, and IDirect3DSwapChain8.
 */
#ifndef CONST_VTABLE
#define CONST_VTABLE
#endif

#include "d3d8_pe_internal.h"

static void pe_dev_addref(d3d8_pe_dev_t *dev) {
    if (dev) dev->iface.lpVtbl->AddRef(&dev->iface);
}

static void pe_dev_release(d3d8_pe_dev_t *dev) {
    if (dev) dev->iface.lpVtbl->Release(&dev->iface);
}

/* ============================================================================
 * IDirect3DVertexBuffer8
 * ============================================================================ */

static HRESULT STDMETHODCALLTYPE vb_qi(IDirect3DVertexBuffer8 *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (d3d8_pe_guid_eq(riid, &IID_IUnknown) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DResource8) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DVertexBuffer8)) {
        This->lpVtbl->AddRef(This);
        *ppv = This;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE vb_addref(IDirect3DVertexBuffer8 *This) {
    return (ULONG)InterlockedIncrement(&((d3d8_pe_vb_t *)This)->refcount);
}

static ULONG STDMETHODCALLTYPE vb_release(IDirect3DVertexBuffer8 *This) {
    d3d8_pe_vb_t *vb = (d3d8_pe_vb_t *)This;
    ULONG ref = (ULONG)InterlockedDecrement(&vb->refcount);
    if (ref == 0u) {
        if (vb->dev && vb->buf_h) (void)D3d8RpcBufDestroy(vb->dev->dev_h, vb->buf_h);
        d3d8_pe_pdata_free_all(&vb->pdata);
        bs_wine_patron_free(vb->shadow);
        pe_dev_release(vb->dev);
        vb->magic = 0u;
        bs_wine_patron_free(vb);
    }
    return ref;
}

static HRESULT STDMETHODCALLTYPE vb_get_dev(IDirect3DVertexBuffer8 *This, IDirect3DDevice8 **out) {
    d3d8_pe_vb_t *vb = (d3d8_pe_vb_t *)This;
    if (!out || !vb->dev) return D3DERR_INVALIDCALL;
    pe_dev_addref(vb->dev);
    *out = &vb->dev->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE vb_set_pd(IDirect3DVertexBuffer8 *This, REFGUID g, const void *d,
                                         DWORD sz, DWORD fl) {
    return d3d8_pe_pdata_set(&((d3d8_pe_vb_t *)This)->pdata, g, d, sz, fl);
}

static HRESULT STDMETHODCALLTYPE vb_get_pd(IDirect3DVertexBuffer8 *This, REFGUID g, void *d,
                                         DWORD *sz) {
    return d3d8_pe_pdata_get(((d3d8_pe_vb_t *)This)->pdata, g, d, sz);
}

static HRESULT STDMETHODCALLTYPE vb_free_pd(IDirect3DVertexBuffer8 *This, REFGUID g) {
    return d3d8_pe_pdata_free(&((d3d8_pe_vb_t *)This)->pdata, g);
}

static DWORD STDMETHODCALLTYPE vb_set_prio(IDirect3DVertexBuffer8 *This, DWORD prio) {
    d3d8_pe_vb_t *vb = (d3d8_pe_vb_t *)This;
    DWORD old = vb->priority;
    vb->priority = prio;
    return old;
}

static DWORD STDMETHODCALLTYPE vb_get_prio(IDirect3DVertexBuffer8 *This) {
    return ((d3d8_pe_vb_t *)This)->priority;
}

static void STDMETHODCALLTYPE vb_preload(IDirect3DVertexBuffer8 *This) { (void)This; }

static D3DRESOURCETYPE STDMETHODCALLTYPE vb_get_type(IDirect3DVertexBuffer8 *This) {
    (void)This;
    return D3DRTYPE_VERTEXBUFFER;
}

static HRESULT STDMETHODCALLTYPE vb_lock(IDirect3DVertexBuffer8 *This, UINT off, UINT len,
                                       BYTE **out_data, DWORD flags) {
    d3d8_pe_vb_t *vb = (d3d8_pe_vb_t *)This;
    if (!out_data || vb->locked || !vb->shadow) return D3DERR_INVALIDCALL;
    if (off == 0u && len == 0u) len = vb->byte_size;
    if (off > vb->byte_size || len > vb->byte_size - off) return D3DERR_INVALIDCALL;

    if (vb->host_dirty && (flags & D3DLOCK_DISCARD) == 0u && len > 0u) {
        int32_t rc = D3d8RpcBufReadback(vb->dev->dev_h, vb->buf_h, off, len, vb->shadow + off);
        if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
        if (off == 0u && len == vb->byte_size) vb->host_dirty = 0u;
    }
    vb->lock_off   = off;
    vb->lock_len   = len;
    vb->lock_flags = flags;
    vb->locked     = 1u;
    *out_data      = vb->shadow + off;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE vb_unlock(IDirect3DVertexBuffer8 *This) {
    d3d8_pe_vb_t *vb = (d3d8_pe_vb_t *)This;
    if (!vb->locked) return D3DERR_INVALIDCALL;
    vb->locked = 0u;
    if ((vb->lock_flags & D3DLOCK_READONLY) != 0u || vb->lock_len == 0u) return D3D_OK;
    int32_t rc = D3d8RpcBufUpload(vb->dev->dev_h, vb->buf_h, vb->lock_off, vb->lock_len,
                                  (uint32_t)vb->lock_flags, vb->shadow + vb->lock_off);
    return d3d8_pe_hr(rc);
}

static HRESULT STDMETHODCALLTYPE vb_get_desc(IDirect3DVertexBuffer8 *This,
                                           D3DVERTEXBUFFER_DESC *out) {
    d3d8_pe_vb_t *vb = (d3d8_pe_vb_t *)This;
    if (!out) return D3DERR_INVALIDCALL;
    out->Format = D3DFMT_VERTEXDATA;
    out->Type   = D3DRTYPE_VERTEXBUFFER;
    out->Usage  = vb->usage;
    out->Pool   = vb->pool;
    out->Size   = vb->byte_size;
    out->FVF    = vb->fvf;
    return D3D_OK;
}

static const IDirect3DVertexBuffer8Vtbl kVbVtbl = {
    .QueryInterface  = vb_qi,
    .AddRef          = vb_addref,
    .Release         = vb_release,
    .GetDevice       = vb_get_dev,
    .SetPrivateData  = vb_set_pd,
    .GetPrivateData  = vb_get_pd,
    .FreePrivateData = vb_free_pd,
    .SetPriority     = vb_set_prio,
    .GetPriority     = vb_get_prio,
    .PreLoad         = vb_preload,
    .GetType         = vb_get_type,
    .Lock            = vb_lock,
    .Unlock          = vb_unlock,
    .GetDesc         = vb_get_desc,
};

HRESULT d3d8_pe_create_vb(d3d8_pe_dev_t *dev, UINT len, DWORD usage, DWORD fvf, D3DPOOL pool,
                          IDirect3DVertexBuffer8 **out_vb) {
    if (!dev || !out_vb || len == 0u) return D3DERR_INVALIDCALL;
    *out_vb = NULL;
    p_d3d8_buf_desc_t bd;
    bs_wine_patron_zero(&bd, sizeof(bd));
    bd.byte_size = len;
    bd.usage     = (uint32_t)usage;
    bd.fvf       = (uint32_t)fvf;
    bd.format    = P_D3D8_FMT_VERTEXDATA;
    bd.pool      = (uint32_t)pool;
    bd.is_index  = 0u;

    uint32_t buf_h = 0u;
    int32_t rc = D3d8RpcBufCreate(dev->dev_h, &bd, &buf_h);
    if (rc != P_D3D8_OK || buf_h == 0u) return d3d8_pe_hr(rc);

    d3d8_pe_vb_t *vb = (d3d8_pe_vb_t *)bs_wine_patron_calloc(1u, sizeof(*vb));
    uint8_t *sh = (uint8_t *)bs_wine_patron_calloc(1u, (size_t)len);
    if (!vb || !sh) {
        bs_wine_patron_free(sh);
        bs_wine_patron_free(vb);
        (void)D3d8RpcBufDestroy(dev->dev_h, buf_h);
        return E_OUTOFMEMORY;
    }
    vb->iface.lpVtbl = &kVbVtbl;
    vb->refcount     = 1;
    vb->magic        = D3D8_PE_MAGIC_VB;
    vb->dev          = dev;
    vb->buf_h        = buf_h;
    vb->byte_size    = len;
    vb->usage        = usage;
    vb->fvf          = fvf;
    vb->pool         = pool;
    vb->shadow       = sh;
    pe_dev_addref(dev);
    *out_vb = &vb->iface;
    return D3D_OK;
}

/* ============================================================================
 * IDirect3DIndexBuffer8
 * ============================================================================ */

static HRESULT STDMETHODCALLTYPE ib_qi(IDirect3DIndexBuffer8 *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (d3d8_pe_guid_eq(riid, &IID_IUnknown) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DResource8) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DIndexBuffer8)) {
        This->lpVtbl->AddRef(This);
        *ppv = This;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE ib_addref(IDirect3DIndexBuffer8 *This) {
    return (ULONG)InterlockedIncrement(&((d3d8_pe_ib_t *)This)->refcount);
}

static ULONG STDMETHODCALLTYPE ib_release(IDirect3DIndexBuffer8 *This) {
    d3d8_pe_ib_t *ib = (d3d8_pe_ib_t *)This;
    ULONG ref = (ULONG)InterlockedDecrement(&ib->refcount);
    if (ref == 0u) {
        if (ib->dev && ib->buf_h) (void)D3d8RpcBufDestroy(ib->dev->dev_h, ib->buf_h);
        d3d8_pe_pdata_free_all(&ib->pdata);
        bs_wine_patron_free(ib->shadow);
        pe_dev_release(ib->dev);
        ib->magic = 0u;
        bs_wine_patron_free(ib);
    }
    return ref;
}

static HRESULT STDMETHODCALLTYPE ib_get_dev(IDirect3DIndexBuffer8 *This, IDirect3DDevice8 **out) {
    d3d8_pe_ib_t *ib = (d3d8_pe_ib_t *)This;
    if (!out || !ib->dev) return D3DERR_INVALIDCALL;
    pe_dev_addref(ib->dev);
    *out = &ib->dev->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE ib_set_pd(IDirect3DIndexBuffer8 *This, REFGUID g, const void *d,
                                         DWORD sz, DWORD fl) {
    return d3d8_pe_pdata_set(&((d3d8_pe_ib_t *)This)->pdata, g, d, sz, fl);
}

static HRESULT STDMETHODCALLTYPE ib_get_pd(IDirect3DIndexBuffer8 *This, REFGUID g, void *d,
                                         DWORD *sz) {
    return d3d8_pe_pdata_get(((d3d8_pe_ib_t *)This)->pdata, g, d, sz);
}

static HRESULT STDMETHODCALLTYPE ib_free_pd(IDirect3DIndexBuffer8 *This, REFGUID g) {
    return d3d8_pe_pdata_free(&((d3d8_pe_ib_t *)This)->pdata, g);
}

static DWORD STDMETHODCALLTYPE ib_set_prio(IDirect3DIndexBuffer8 *This, DWORD prio) {
    d3d8_pe_ib_t *ib = (d3d8_pe_ib_t *)This;
    DWORD old = ib->priority;
    ib->priority = prio;
    return old;
}

static DWORD STDMETHODCALLTYPE ib_get_prio(IDirect3DIndexBuffer8 *This) {
    return ((d3d8_pe_ib_t *)This)->priority;
}

static void STDMETHODCALLTYPE ib_preload(IDirect3DIndexBuffer8 *This) { (void)This; }

static D3DRESOURCETYPE STDMETHODCALLTYPE ib_get_type(IDirect3DIndexBuffer8 *This) {
    (void)This;
    return D3DRTYPE_INDEXBUFFER;
}

static HRESULT STDMETHODCALLTYPE ib_lock(IDirect3DIndexBuffer8 *This, UINT off, UINT len,
                                       BYTE **out_data, DWORD flags) {
    d3d8_pe_ib_t *ib = (d3d8_pe_ib_t *)This;
    if (!out_data || ib->locked || !ib->shadow) return D3DERR_INVALIDCALL;
    if (off == 0u && len == 0u) len = ib->byte_size;
    if (off > ib->byte_size || len > ib->byte_size - off) return D3DERR_INVALIDCALL;
    ib->lock_off   = off;
    ib->lock_len   = len;
    ib->lock_flags = flags;
    ib->locked     = 1u;
    *out_data      = ib->shadow + off;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE ib_unlock(IDirect3DIndexBuffer8 *This) {
    d3d8_pe_ib_t *ib = (d3d8_pe_ib_t *)This;
    if (!ib->locked) return D3DERR_INVALIDCALL;
    ib->locked = 0u;
    if ((ib->lock_flags & D3DLOCK_READONLY) != 0u || ib->lock_len == 0u) return D3D_OK;
    int32_t rc = D3d8RpcBufUpload(ib->dev->dev_h, ib->buf_h, ib->lock_off, ib->lock_len,
                                  (uint32_t)ib->lock_flags, ib->shadow + ib->lock_off);
    return d3d8_pe_hr(rc);
}

static HRESULT STDMETHODCALLTYPE ib_get_desc(IDirect3DIndexBuffer8 *This, D3DINDEXBUFFER_DESC *out) {
    d3d8_pe_ib_t *ib = (d3d8_pe_ib_t *)This;
    if (!out) return D3DERR_INVALIDCALL;
    out->Format = ib->format;
    out->Type   = D3DRTYPE_INDEXBUFFER;
    out->Usage  = ib->usage;
    out->Pool   = ib->pool;
    out->Size   = ib->byte_size;
    return D3D_OK;
}

static const IDirect3DIndexBuffer8Vtbl kIbVtbl = {
    .QueryInterface  = ib_qi,
    .AddRef          = ib_addref,
    .Release         = ib_release,
    .GetDevice       = ib_get_dev,
    .SetPrivateData  = ib_set_pd,
    .GetPrivateData  = ib_get_pd,
    .FreePrivateData = ib_free_pd,
    .SetPriority     = ib_set_prio,
    .GetPriority     = ib_get_prio,
    .PreLoad         = ib_preload,
    .GetType         = ib_get_type,
    .Lock            = ib_lock,
    .Unlock          = ib_unlock,
    .GetDesc         = ib_get_desc,
};

HRESULT d3d8_pe_create_ib(d3d8_pe_dev_t *dev, UINT len, DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                          IDirect3DIndexBuffer8 **out_ib) {
    if (!dev || !out_ib || len == 0u) return D3DERR_INVALIDCALL;
    *out_ib = NULL;
    p_d3d8_buf_desc_t bd;
    bs_wine_patron_zero(&bd, sizeof(bd));
    bd.byte_size = len;
    bd.usage     = (uint32_t)usage;
    bd.format    = (uint32_t)fmt;
    bd.pool      = (uint32_t)pool;
    bd.is_index  = 1u;

    uint32_t buf_h = 0u;
    int32_t rc = D3d8RpcBufCreate(dev->dev_h, &bd, &buf_h);
    if (rc != P_D3D8_OK || buf_h == 0u) return d3d8_pe_hr(rc);

    d3d8_pe_ib_t *ib = (d3d8_pe_ib_t *)bs_wine_patron_calloc(1u, sizeof(*ib));
    uint8_t *sh = (uint8_t *)bs_wine_patron_calloc(1u, (size_t)len);
    if (!ib || !sh) {
        bs_wine_patron_free(sh);
        bs_wine_patron_free(ib);
        (void)D3d8RpcBufDestroy(dev->dev_h, buf_h);
        return E_OUTOFMEMORY;
    }
    ib->iface.lpVtbl = &kIbVtbl;
    ib->refcount     = 1;
    ib->magic        = D3D8_PE_MAGIC_IB;
    ib->dev          = dev;
    ib->buf_h        = buf_h;
    ib->byte_size    = len;
    ib->usage        = usage;
    ib->format       = fmt;
    ib->pool         = pool;
    ib->shadow       = sh;
    pe_dev_addref(dev);
    *out_ib = &ib->iface;
    return D3D_OK;
}

/* ============================================================================
 * IDirect3DSurface8
 * ============================================================================ */

static void surf_free_fields(d3d8_pe_surf_t *s) {
    if (!s) return;
    bs_wine_patron_free(s->lock_buf);
    s->lock_buf = NULL;
    d3d8_pe_pdata_free_all(&s->pdata);
    s->magic = 0u;
    bs_wine_patron_free(s);
}

static HRESULT STDMETHODCALLTYPE surf_qi(IDirect3DSurface8 *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (d3d8_pe_guid_eq(riid, &IID_IUnknown) || d3d8_pe_guid_eq(riid, &IID_IDirect3DSurface8)) {
        This->lpVtbl->AddRef(This);
        *ppv = This;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE surf_addref(IDirect3DSurface8 *This) {
    d3d8_pe_surf_t *s = (d3d8_pe_surf_t *)This;
    if (s->container) return s->container->lpVtbl->AddRef(s->container);
    return (ULONG)InterlockedIncrement(&s->refcount);
}

static ULONG STDMETHODCALLTYPE surf_release(IDirect3DSurface8 *This) {
    d3d8_pe_surf_t *s = (d3d8_pe_surf_t *)This;
    if (s->container) return s->container->lpVtbl->Release(s->container);
    ULONG ref = (ULONG)InterlockedDecrement(&s->refcount);
    if (ref == 0u) {
        if (s->owns_tex && s->dev && s->tex_h) {
            (void)D3d8RpcTexDestroy(s->dev->dev_h, s->tex_h);
        }
        if (s->owns_tex) pe_dev_release(s->dev);
        surf_free_fields(s);
    }
    return ref;
}

static HRESULT STDMETHODCALLTYPE surf_get_dev(IDirect3DSurface8 *This, IDirect3DDevice8 **out) {
    d3d8_pe_surf_t *s = (d3d8_pe_surf_t *)This;
    if (!out || !s->dev) return D3DERR_INVALIDCALL;
    pe_dev_addref(s->dev);
    *out = &s->dev->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE surf_set_pd(IDirect3DSurface8 *This, REFGUID g, const void *d,
                                           DWORD sz, DWORD fl) {
    return d3d8_pe_pdata_set(&((d3d8_pe_surf_t *)This)->pdata, g, d, sz, fl);
}

static HRESULT STDMETHODCALLTYPE surf_get_pd(IDirect3DSurface8 *This, REFGUID g, void *d,
                                           DWORD *sz) {
    return d3d8_pe_pdata_get(((d3d8_pe_surf_t *)This)->pdata, g, d, sz);
}

static HRESULT STDMETHODCALLTYPE surf_free_pd(IDirect3DSurface8 *This, REFGUID g) {
    return d3d8_pe_pdata_free(&((d3d8_pe_surf_t *)This)->pdata, g);
}

static HRESULT STDMETHODCALLTYPE surf_get_container(IDirect3DSurface8 *This, REFIID riid,
                                                    void **out) {
    d3d8_pe_surf_t *s = (d3d8_pe_surf_t *)This;
    if (!out) return D3DERR_INVALIDCALL;
    *out = NULL;
    IUnknown *c = s->container ? s->container : (s->dev ? (IUnknown *)&s->dev->iface : NULL);
    if (!c) return E_NOINTERFACE;
    return c->lpVtbl->QueryInterface(c, riid, out);
}

static HRESULT STDMETHODCALLTYPE surf_get_desc(IDirect3DSurface8 *This, D3DSURFACE_DESC *out) {
    d3d8_pe_surf_t *s = (d3d8_pe_surf_t *)This;
    if (!out) return D3DERR_INVALIDCALL;
    uint32_t bytes = 0u;
    (void)d3d8_pe_fmt_metrics(s->format, s->width, s->height, NULL, NULL, &bytes);
    out->Format          = s->format;
    out->Type            = D3DRTYPE_SURFACE;
    out->Usage           = s->usage;
    out->Pool            = s->pool;
    out->Size            = bytes;
    out->MultiSampleType = s->msaa;
    out->Width           = s->width;
    out->Height          = s->height;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE surf_lock_rect(IDirect3DSurface8 *This, D3DLOCKED_RECT *locked,
                                                const RECT *rect, DWORD flags) {
    d3d8_pe_surf_t *s = (d3d8_pe_surf_t *)This;
    if (!locked || s->locked || !s->dev || s->tex_h == 0u) return D3DERR_INVALIDCALL;

    p_d3d8_box_t box = { 0u, 0u, s->width, s->height, 0u, 1u };
    uint8_t has_box = 0u;
    if (rect) {
        if (rect->left < 0 || rect->top < 0 ||
            rect->right <= rect->left || rect->bottom <= rect->top ||
            (uint32_t)rect->right > s->width || (uint32_t)rect->bottom > s->height) {
            return D3DERR_INVALIDCALL;
        }
        box.left   = (uint32_t)rect->left;
        box.top    = (uint32_t)rect->top;
        box.right  = (uint32_t)rect->right;
        box.bottom = (uint32_t)rect->bottom;
        has_box    = 1u;
    }

    uint32_t bw = box.right - box.left;
    uint32_t bh = box.bottom - box.top;
    uint32_t pitch = 0u, rows = 0u, bytes = 0u;
    if (!d3d8_pe_fmt_metrics(s->format, bw, bh, &pitch, &rows, &bytes) || bytes == 0u) {
        return D3DERR_INVALIDCALL;
    }
    uint8_t *buf = (uint8_t *)bs_wine_patron_calloc(1u, (size_t)bytes);
    if (!buf) return E_OUTOFMEMORY;

    if ((flags & D3DLOCK_DISCARD) == 0u) {
        int32_t rrc = D3d8RpcTexReadback(s->dev->dev_h, s->tex_h, s->mip, s->slice,
                                         has_box ? &box : NULL, buf, pitch, 0u);
        if (rrc != P_D3D8_OK && (flags & D3DLOCK_READONLY) != 0u) {
            bs_wine_patron_free(buf);
            return d3d8_pe_hr(rrc);
        }
    }

    s->lock_buf     = buf;
    s->lock_pitch   = pitch;
    s->lock_box     = box;
    s->has_lock_box = has_box;
    s->lock_flags   = flags;
    s->locked       = 1u;
    locked->Pitch   = (INT)pitch;
    locked->pBits   = buf;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE surf_unlock_rect(IDirect3DSurface8 *This) {
    d3d8_pe_surf_t *s = (d3d8_pe_surf_t *)This;
    if (!s->locked) return D3DERR_INVALIDCALL;
    HRESULT hr = D3D_OK;
    if ((s->lock_flags & D3DLOCK_READONLY) == 0u && s->lock_buf && s->dev && s->tex_h) {
        int32_t rc = D3d8RpcTexUpload(s->dev->dev_h, s->tex_h, s->mip, s->slice,
                                      s->has_lock_box ? &s->lock_box : NULL,
                                      s->lock_buf, s->lock_pitch, 0u);
        hr = d3d8_pe_hr(rc);
    }
    bs_wine_patron_free(s->lock_buf);
    s->lock_buf = NULL;
    s->locked   = 0u;
    return hr;
}

static const IDirect3DSurface8Vtbl kSurfVtbl = {
    .QueryInterface  = surf_qi,
    .AddRef          = surf_addref,
    .Release         = surf_release,
    .GetDevice       = surf_get_dev,
    .SetPrivateData  = surf_set_pd,
    .GetPrivateData  = surf_get_pd,
    .FreePrivateData = surf_free_pd,
    .GetContainer    = surf_get_container,
    .GetDesc         = surf_get_desc,
    .LockRect        = surf_lock_rect,
    .UnlockRect      = surf_unlock_rect,
};

HRESULT d3d8_pe_create_surface(d3d8_pe_dev_t *dev, IUnknown *container, uint32_t tex_h,
                               uint32_t owns_tex, uint32_t mip, uint32_t slice,
                               uint32_t w, uint32_t h, D3DFORMAT fmt, DWORD usage,
                               D3DPOOL pool, D3DMULTISAMPLE_TYPE msaa,
                               d3d8_pe_surf_t **out_surf) {
    if (!dev || !out_surf) return D3DERR_INVALIDCALL;
    *out_surf = NULL;
    d3d8_pe_surf_t *s = (d3d8_pe_surf_t *)bs_wine_patron_calloc(1u, sizeof(*s));
    if (!s) return E_OUTOFMEMORY;
    s->iface.lpVtbl = &kSurfVtbl;
    s->refcount     = 1;
    s->magic        = D3D8_PE_MAGIC_SURF;
    s->dev          = dev;
    s->container    = container;
    s->tex_h        = tex_h;
    s->owns_tex     = owns_tex;
    s->mip          = mip;
    s->slice        = slice;
    s->width        = w;
    s->height       = h;
    s->format       = fmt;
    s->usage        = usage;
    s->pool         = pool;
    s->msaa         = msaa;
    if (owns_tex) pe_dev_addref(dev);
    *out_surf = s;
    return D3D_OK;
}

/* ============================================================================
 * IDirect3DTexture8
 * ============================================================================ */

static d3d8_pe_surf_t *tex_ensure_level(d3d8_pe_tex_t *t, UINT level) {
    if (!t || level >= t->levels) return NULL;
    if (!t->surfs[level]) {
        uint32_t lw = d3d8_pe_mip_dim(t->width, level);
        uint32_t lh = d3d8_pe_mip_dim(t->height, level);
        if (d3d8_pe_create_surface(t->dev, (IUnknown *)&t->iface, t->tex_h, 0u, level, 0u,
                                   lw, lh, t->format, t->usage, t->pool, D3DMULTISAMPLE_NONE,
                                   &t->surfs[level]) != D3D_OK) {
            return NULL;
        }
    }
    return t->surfs[level];
}

static HRESULT STDMETHODCALLTYPE tex_qi(IDirect3DTexture8 *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (d3d8_pe_guid_eq(riid, &IID_IUnknown) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DResource8) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DBaseTexture8) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DTexture8)) {
        This->lpVtbl->AddRef(This);
        *ppv = This;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE tex_addref(IDirect3DTexture8 *This) {
    return (ULONG)InterlockedIncrement(&((d3d8_pe_tex_t *)This)->refcount);
}

static ULONG STDMETHODCALLTYPE tex_release(IDirect3DTexture8 *This) {
    d3d8_pe_tex_t *t = (d3d8_pe_tex_t *)This;
    ULONG ref = (ULONG)InterlockedDecrement(&t->refcount);
    if (ref == 0u) {
        if (t->surfs) {
            for (uint32_t i = 0u; i < t->levels; i++) surf_free_fields(t->surfs[i]);
            bs_wine_patron_free(t->surfs);
        }
        if (t->dev && t->tex_h) (void)D3d8RpcTexDestroy(t->dev->dev_h, t->tex_h);
        d3d8_pe_pdata_free_all(&t->pdata);
        pe_dev_release(t->dev);
        t->magic = 0u;
        bs_wine_patron_free(t);
    }
    return ref;
}

static HRESULT STDMETHODCALLTYPE tex_get_dev(IDirect3DTexture8 *This, IDirect3DDevice8 **out) {
    d3d8_pe_tex_t *t = (d3d8_pe_tex_t *)This;
    if (!out || !t->dev) return D3DERR_INVALIDCALL;
    pe_dev_addref(t->dev);
    *out = &t->dev->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE tex_set_pd(IDirect3DTexture8 *This, REFGUID g, const void *d,
                                          DWORD sz, DWORD fl) {
    return d3d8_pe_pdata_set(&((d3d8_pe_tex_t *)This)->pdata, g, d, sz, fl);
}

static HRESULT STDMETHODCALLTYPE tex_get_pd(IDirect3DTexture8 *This, REFGUID g, void *d,
                                          DWORD *sz) {
    return d3d8_pe_pdata_get(((d3d8_pe_tex_t *)This)->pdata, g, d, sz);
}

static HRESULT STDMETHODCALLTYPE tex_free_pd(IDirect3DTexture8 *This, REFGUID g) {
    return d3d8_pe_pdata_free(&((d3d8_pe_tex_t *)This)->pdata, g);
}

static DWORD STDMETHODCALLTYPE tex_set_prio(IDirect3DTexture8 *This, DWORD prio) {
    d3d8_pe_tex_t *t = (d3d8_pe_tex_t *)This;
    DWORD old = t->priority;
    t->priority = prio;
    return old;
}

static DWORD STDMETHODCALLTYPE tex_get_prio(IDirect3DTexture8 *This) {
    return ((d3d8_pe_tex_t *)This)->priority;
}

static void STDMETHODCALLTYPE tex_preload(IDirect3DTexture8 *This) { (void)This; }

static D3DRESOURCETYPE STDMETHODCALLTYPE tex_get_type(IDirect3DTexture8 *This) {
    (void)This;
    return D3DRTYPE_TEXTURE;
}

static DWORD STDMETHODCALLTYPE tex_set_lod(IDirect3DTexture8 *This, DWORD lod) {
    d3d8_pe_tex_t *t = (d3d8_pe_tex_t *)This;
    DWORD old = t->lod;
    t->lod = (lod < t->levels) ? lod : (t->levels - 1u);
    return old;
}

static DWORD STDMETHODCALLTYPE tex_get_lod(IDirect3DTexture8 *This) {
    return ((d3d8_pe_tex_t *)This)->lod;
}

static DWORD STDMETHODCALLTYPE tex_get_level_cnt(IDirect3DTexture8 *This) {
    return ((d3d8_pe_tex_t *)This)->levels;
}

static HRESULT STDMETHODCALLTYPE tex_get_level_desc(IDirect3DTexture8 *This, UINT level,
                                                    D3DSURFACE_DESC *out) {
    d3d8_pe_tex_t *t = (d3d8_pe_tex_t *)This;
    if (!out || level >= t->levels) return D3DERR_INVALIDCALL;
    uint32_t lw = d3d8_pe_mip_dim(t->width, level);
    uint32_t lh = d3d8_pe_mip_dim(t->height, level);
    uint32_t bytes = 0u;
    (void)d3d8_pe_fmt_metrics(t->format, lw, lh, NULL, NULL, &bytes);
    out->Format          = t->format;
    out->Type            = D3DRTYPE_SURFACE;
    out->Usage           = t->usage;
    out->Pool            = t->pool;
    out->Size            = bytes;
    out->MultiSampleType = D3DMULTISAMPLE_NONE;
    out->Width           = lw;
    out->Height          = lh;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE tex_get_surf(IDirect3DTexture8 *This, UINT level,
                                              IDirect3DSurface8 **out) {
    d3d8_pe_tex_t *t = (d3d8_pe_tex_t *)This;
    if (!out || level >= t->levels) return D3DERR_INVALIDCALL;
    d3d8_pe_surf_t *s = tex_ensure_level(t, level);
    if (!s) return E_OUTOFMEMORY;
    s->iface.lpVtbl->AddRef(&s->iface);
    *out = &s->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE tex_lock_rect(IDirect3DTexture8 *This, UINT level,
                                               D3DLOCKED_RECT *locked, const RECT *rect,
                                               DWORD flags) {
    d3d8_pe_surf_t *s = tex_ensure_level((d3d8_pe_tex_t *)This, level);
    if (!s) return D3DERR_INVALIDCALL;
    return surf_lock_rect(&s->iface, locked, rect, flags);
}

static HRESULT STDMETHODCALLTYPE tex_unlock_rect(IDirect3DTexture8 *This, UINT level) {
    d3d8_pe_tex_t *t = (d3d8_pe_tex_t *)This;
    if (level >= t->levels || !t->surfs[level]) return D3DERR_INVALIDCALL;
    return surf_unlock_rect(&t->surfs[level]->iface);
}

static HRESULT STDMETHODCALLTYPE tex_add_dirty(IDirect3DTexture8 *This, const RECT *r) {
    (void)This;
    (void)r;
    return D3D_OK;
}

static const IDirect3DTexture8Vtbl kTexVtbl = {
    .QueryInterface  = tex_qi,
    .AddRef          = tex_addref,
    .Release         = tex_release,
    .GetDevice       = tex_get_dev,
    .SetPrivateData  = tex_set_pd,
    .GetPrivateData  = tex_get_pd,
    .FreePrivateData = tex_free_pd,
    .SetPriority     = tex_set_prio,
    .GetPriority     = tex_get_prio,
    .PreLoad         = tex_preload,
    .GetType         = tex_get_type,
    .SetLOD          = tex_set_lod,
    .GetLOD          = tex_get_lod,
    .GetLevelCount   = tex_get_level_cnt,
    .GetLevelDesc    = tex_get_level_desc,
    .GetSurfaceLevel = tex_get_surf,
    .LockRect        = tex_lock_rect,
    .UnlockRect      = tex_unlock_rect,
    .AddDirtyRect    = tex_add_dirty,
};

HRESULT d3d8_pe_create_tex(d3d8_pe_dev_t *dev, UINT w, UINT h, UINT levels, DWORD usage,
                           D3DFORMAT fmt, D3DPOOL pool, IDirect3DTexture8 **out_tex) {
    if (!dev || !out_tex || w == 0u || h == 0u) return D3DERR_INVALIDCALL;
    *out_tex = NULL;
    uint32_t mips = d3d8_pe_mip_count(w, h, 1u, levels);
    p_d3d8_tex_desc_t td;
    bs_wine_patron_zero(&td, sizeof(td));
    td.rtype        = P_D3D8_RTYPE_TEXTURE;
    td.width        = w;
    td.height       = h;
    td.depth        = 1u;
    td.mip_levels   = mips;
    td.format       = (uint32_t)fmt;
    td.usage        = (uint32_t)usage;
    td.pool         = (uint32_t)pool;
    td.sample_count = 1u;

    uint32_t tex_h = 0u;
    int32_t rc = D3d8RpcTexCreate(dev->dev_h, &td, &tex_h);
    if (rc != P_D3D8_OK || tex_h == 0u) return d3d8_pe_hr(rc);

    d3d8_pe_tex_t *t = (d3d8_pe_tex_t *)bs_wine_patron_calloc(1u, sizeof(*t));
    d3d8_pe_surf_t **arr = (d3d8_pe_surf_t **)bs_wine_patron_calloc(mips, sizeof(*arr));
    if (!t || !arr) {
        bs_wine_patron_free(arr);
        bs_wine_patron_free(t);
        (void)D3d8RpcTexDestroy(dev->dev_h, tex_h);
        return E_OUTOFMEMORY;
    }
    t->iface.lpVtbl = &kTexVtbl;
    t->refcount     = 1;
    t->magic        = D3D8_PE_MAGIC_TEX;
    t->dev          = dev;
    t->tex_h        = tex_h;
    t->width        = w;
    t->height       = h;
    t->levels       = mips;
    t->usage        = usage;
    t->format       = fmt;
    t->pool         = pool;
    t->surfs        = arr;
    pe_dev_addref(dev);
    *out_tex = &t->iface;
    return D3D_OK;
}

/* ============================================================================
 * IDirect3DCubeTexture8
 * ============================================================================ */

static d3d8_pe_surf_t *cube_ensure_surf(d3d8_pe_cube_t *c, D3DCUBEMAP_FACES face, UINT level) {
    if (!c || (uint32_t)face >= 6u || level >= c->levels) return NULL;
    uint32_t idx = (uint32_t)face * c->levels + level;
    if (!c->surfs[idx]) {
        uint32_t ld = d3d8_pe_mip_dim(c->edge, level);
        if (d3d8_pe_create_surface(c->dev, (IUnknown *)&c->iface, c->tex_h, 0u, level,
                                   (uint32_t)face, ld, ld, c->format, c->usage, c->pool,
                                   D3DMULTISAMPLE_NONE, &c->surfs[idx]) != D3D_OK) {
            return NULL;
        }
    }
    return c->surfs[idx];
}

static HRESULT STDMETHODCALLTYPE cube_qi(IDirect3DCubeTexture8 *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (d3d8_pe_guid_eq(riid, &IID_IUnknown) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DResource8) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DBaseTexture8) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DCubeTexture8)) {
        This->lpVtbl->AddRef(This);
        *ppv = This;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE cube_addref(IDirect3DCubeTexture8 *This) {
    return (ULONG)InterlockedIncrement(&((d3d8_pe_cube_t *)This)->refcount);
}

static ULONG STDMETHODCALLTYPE cube_release(IDirect3DCubeTexture8 *This) {
    d3d8_pe_cube_t *c = (d3d8_pe_cube_t *)This;
    ULONG ref = (ULONG)InterlockedDecrement(&c->refcount);
    if (ref == 0u) {
        if (c->surfs) {
            for (uint32_t i = 0u; i < 6u * c->levels; i++) surf_free_fields(c->surfs[i]);
            bs_wine_patron_free(c->surfs);
        }
        if (c->dev && c->tex_h) (void)D3d8RpcTexDestroy(c->dev->dev_h, c->tex_h);
        d3d8_pe_pdata_free_all(&c->pdata);
        pe_dev_release(c->dev);
        c->magic = 0u;
        bs_wine_patron_free(c);
    }
    return ref;
}

static HRESULT STDMETHODCALLTYPE cube_get_dev(IDirect3DCubeTexture8 *This, IDirect3DDevice8 **out) {
    d3d8_pe_cube_t *c = (d3d8_pe_cube_t *)This;
    if (!out || !c->dev) return D3DERR_INVALIDCALL;
    pe_dev_addref(c->dev);
    *out = &c->dev->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE cube_set_pd(IDirect3DCubeTexture8 *This, REFGUID g, const void *d,
                                           DWORD sz, DWORD fl) {
    return d3d8_pe_pdata_set(&((d3d8_pe_cube_t *)This)->pdata, g, d, sz, fl);
}

static HRESULT STDMETHODCALLTYPE cube_get_pd(IDirect3DCubeTexture8 *This, REFGUID g, void *d,
                                           DWORD *sz) {
    return d3d8_pe_pdata_get(((d3d8_pe_cube_t *)This)->pdata, g, d, sz);
}

static HRESULT STDMETHODCALLTYPE cube_free_pd(IDirect3DCubeTexture8 *This, REFGUID g) {
    return d3d8_pe_pdata_free(&((d3d8_pe_cube_t *)This)->pdata, g);
}

static DWORD STDMETHODCALLTYPE cube_set_prio(IDirect3DCubeTexture8 *This, DWORD prio) {
    d3d8_pe_cube_t *c = (d3d8_pe_cube_t *)This;
    DWORD old = c->priority;
    c->priority = prio;
    return old;
}

static DWORD STDMETHODCALLTYPE cube_get_prio(IDirect3DCubeTexture8 *This) {
    return ((d3d8_pe_cube_t *)This)->priority;
}

static void STDMETHODCALLTYPE cube_preload(IDirect3DCubeTexture8 *This) { (void)This; }

static D3DRESOURCETYPE STDMETHODCALLTYPE cube_get_type(IDirect3DCubeTexture8 *This) {
    (void)This;
    return D3DRTYPE_CUBETEXTURE;
}

static DWORD STDMETHODCALLTYPE cube_set_lod(IDirect3DCubeTexture8 *This, DWORD lod) {
    d3d8_pe_cube_t *c = (d3d8_pe_cube_t *)This;
    DWORD old = c->lod;
    c->lod = (lod < c->levels) ? lod : (c->levels - 1u);
    return old;
}

static DWORD STDMETHODCALLTYPE cube_get_lod(IDirect3DCubeTexture8 *This) {
    return ((d3d8_pe_cube_t *)This)->lod;
}

static DWORD STDMETHODCALLTYPE cube_get_level_cnt(IDirect3DCubeTexture8 *This) {
    return ((d3d8_pe_cube_t *)This)->levels;
}

static HRESULT STDMETHODCALLTYPE cube_get_level_desc(IDirect3DCubeTexture8 *This, UINT level,
                                                     D3DSURFACE_DESC *out) {
    d3d8_pe_cube_t *c = (d3d8_pe_cube_t *)This;
    if (!out || level >= c->levels) return D3DERR_INVALIDCALL;
    uint32_t ld = d3d8_pe_mip_dim(c->edge, level);
    uint32_t bytes = 0u;
    (void)d3d8_pe_fmt_metrics(c->format, ld, ld, NULL, NULL, &bytes);
    out->Format          = c->format;
    out->Type            = D3DRTYPE_SURFACE;
    out->Usage           = c->usage;
    out->Pool            = c->pool;
    out->Size            = bytes;
    out->MultiSampleType = D3DMULTISAMPLE_NONE;
    out->Width           = ld;
    out->Height          = ld;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE cube_get_surf(IDirect3DCubeTexture8 *This, D3DCUBEMAP_FACES face,
                                               UINT level, IDirect3DSurface8 **out) {
    if (!out) return D3DERR_INVALIDCALL;
    d3d8_pe_surf_t *s = cube_ensure_surf((d3d8_pe_cube_t *)This, face, level);
    if (!s) return D3DERR_INVALIDCALL;
    s->iface.lpVtbl->AddRef(&s->iface);
    *out = &s->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE cube_lock_rect(IDirect3DCubeTexture8 *This, D3DCUBEMAP_FACES face,
                                                UINT level, D3DLOCKED_RECT *locked,
                                                const RECT *rect, DWORD flags) {
    d3d8_pe_surf_t *s = cube_ensure_surf((d3d8_pe_cube_t *)This, face, level);
    if (!s) return D3DERR_INVALIDCALL;
    return surf_lock_rect(&s->iface, locked, rect, flags);
}

static HRESULT STDMETHODCALLTYPE cube_unlock_rect(IDirect3DCubeTexture8 *This,
                                                  D3DCUBEMAP_FACES face, UINT level) {
    d3d8_pe_cube_t *c = (d3d8_pe_cube_t *)This;
    if ((uint32_t)face >= 6u || level >= c->levels) return D3DERR_INVALIDCALL;
    d3d8_pe_surf_t *s = c->surfs[(uint32_t)face * c->levels + level];
    if (!s) return D3DERR_INVALIDCALL;
    return surf_unlock_rect(&s->iface);
}

static HRESULT STDMETHODCALLTYPE cube_add_dirty(IDirect3DCubeTexture8 *This, D3DCUBEMAP_FACES face,
                                                const RECT *r) {
    (void)This;
    (void)face;
    (void)r;
    return D3D_OK;
}

static const IDirect3DCubeTexture8Vtbl kCubeVtbl = {
    .QueryInterface    = cube_qi,
    .AddRef            = cube_addref,
    .Release           = cube_release,
    .GetDevice         = cube_get_dev,
    .SetPrivateData    = cube_set_pd,
    .GetPrivateData    = cube_get_pd,
    .FreePrivateData   = cube_free_pd,
    .SetPriority       = cube_set_prio,
    .GetPriority       = cube_get_prio,
    .PreLoad           = cube_preload,
    .GetType           = cube_get_type,
    .SetLOD            = cube_set_lod,
    .GetLOD            = cube_get_lod,
    .GetLevelCount     = cube_get_level_cnt,
    .GetLevelDesc      = cube_get_level_desc,
    .GetCubeMapSurface = cube_get_surf,
    .LockRect          = cube_lock_rect,
    .UnlockRect        = cube_unlock_rect,
    .AddDirtyRect      = cube_add_dirty,
};

HRESULT d3d8_pe_create_cube(d3d8_pe_dev_t *dev, UINT edge, UINT levels, DWORD usage,
                            D3DFORMAT fmt, D3DPOOL pool, IDirect3DCubeTexture8 **out_cube) {
    if (!dev || !out_cube || edge == 0u) return D3DERR_INVALIDCALL;
    *out_cube = NULL;
    uint32_t mips = d3d8_pe_mip_count(edge, edge, 1u, levels);
    p_d3d8_tex_desc_t td;
    bs_wine_patron_zero(&td, sizeof(td));
    td.rtype        = P_D3D8_RTYPE_CUBETEXTURE;
    td.width        = edge;
    td.height       = edge;
    td.depth        = 1u;
    td.mip_levels   = mips;
    td.format       = (uint32_t)fmt;
    td.usage        = (uint32_t)usage;
    td.pool         = (uint32_t)pool;
    td.sample_count = 1u;

    uint32_t tex_h = 0u;
    int32_t rc = D3d8RpcTexCreate(dev->dev_h, &td, &tex_h);
    if (rc != P_D3D8_OK || tex_h == 0u) return d3d8_pe_hr(rc);

    d3d8_pe_cube_t *c = (d3d8_pe_cube_t *)bs_wine_patron_calloc(1u, sizeof(*c));
    d3d8_pe_surf_t **arr = (d3d8_pe_surf_t **)bs_wine_patron_calloc(6u * mips, sizeof(*arr));
    if (!c || !arr) {
        bs_wine_patron_free(arr);
        bs_wine_patron_free(c);
        (void)D3d8RpcTexDestroy(dev->dev_h, tex_h);
        return E_OUTOFMEMORY;
    }
    c->iface.lpVtbl = &kCubeVtbl;
    c->refcount     = 1;
    c->magic        = D3D8_PE_MAGIC_CUBE;
    c->dev          = dev;
    c->tex_h        = tex_h;
    c->edge         = edge;
    c->levels       = mips;
    c->usage        = usage;
    c->format       = fmt;
    c->pool         = pool;
    c->surfs        = arr;
    pe_dev_addref(dev);
    *out_cube = &c->iface;
    return D3D_OK;
}

/* ============================================================================
 * IDirect3DVolume8 & IDirect3DVolumeTexture8
 * ============================================================================ */

static void vol_free_fields(d3d8_pe_vol_t *v) {
    if (!v) return;
    bs_wine_patron_free(v->lock_buf);
    v->lock_buf = NULL;
    d3d8_pe_pdata_free_all(&v->pdata);
    v->magic = 0u;
    bs_wine_patron_free(v);
}

static HRESULT STDMETHODCALLTYPE vol_qi(IDirect3DVolume8 *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (d3d8_pe_guid_eq(riid, &IID_IUnknown) || d3d8_pe_guid_eq(riid, &IID_IDirect3DVolume8)) {
        This->lpVtbl->AddRef(This);
        *ppv = This;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE vol_addref(IDirect3DVolume8 *This) {
    d3d8_pe_vol_t *v = (d3d8_pe_vol_t *)This;
    return v->container ? v->container->lpVtbl->AddRef(v->container)
                        : (ULONG)InterlockedIncrement(&v->refcount);
}

static ULONG STDMETHODCALLTYPE vol_release(IDirect3DVolume8 *This) {
    d3d8_pe_vol_t *v = (d3d8_pe_vol_t *)This;
    if (v->container) return v->container->lpVtbl->Release(v->container);
    ULONG ref = (ULONG)InterlockedDecrement(&v->refcount);
    if (ref == 0u) vol_free_fields(v);
    return ref;
}

static HRESULT STDMETHODCALLTYPE vol_get_dev(IDirect3DVolume8 *This, IDirect3DDevice8 **out) {
    d3d8_pe_vol_t *v = (d3d8_pe_vol_t *)This;
    if (!out || !v->dev) return D3DERR_INVALIDCALL;
    pe_dev_addref(v->dev);
    *out = &v->dev->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE vol_set_pd(IDirect3DVolume8 *This, REFGUID g, const void *d,
                                          DWORD sz, DWORD fl) {
    return d3d8_pe_pdata_set(&((d3d8_pe_vol_t *)This)->pdata, g, d, sz, fl);
}

static HRESULT STDMETHODCALLTYPE vol_get_pd(IDirect3DVolume8 *This, REFGUID g, void *d,
                                          DWORD *sz) {
    return d3d8_pe_pdata_get(((d3d8_pe_vol_t *)This)->pdata, g, d, sz);
}

static HRESULT STDMETHODCALLTYPE vol_free_pd(IDirect3DVolume8 *This, REFGUID g) {
    return d3d8_pe_pdata_free(&((d3d8_pe_vol_t *)This)->pdata, g);
}

static HRESULT STDMETHODCALLTYPE vol_get_container(IDirect3DVolume8 *This, REFIID riid,
                                                   void **out) {
    d3d8_pe_vol_t *v = (d3d8_pe_vol_t *)This;
    if (!out) return D3DERR_INVALIDCALL;
    *out = NULL;
    return v->container ? v->container->lpVtbl->QueryInterface(v->container, riid, out)
                        : E_NOINTERFACE;
}

static HRESULT STDMETHODCALLTYPE vol_get_desc(IDirect3DVolume8 *This, D3DVOLUME_DESC *out) {
    d3d8_pe_vol_t *v = (d3d8_pe_vol_t *)This;
    if (!out) return D3DERR_INVALIDCALL;
    uint32_t slice_b = 0u;
    (void)d3d8_pe_fmt_metrics(v->format, v->width, v->height, NULL, NULL, &slice_b);
    out->Format = v->format;
    out->Type   = D3DRTYPE_VOLUME;
    out->Usage  = v->usage;
    out->Pool   = v->pool;
    out->Size   = slice_b * v->depth;
    out->Width  = v->width;
    out->Height = v->height;
    out->Depth  = v->depth;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE vol_lock_box(IDirect3DVolume8 *This, D3DLOCKED_BOX *locked,
                                              const D3DBOX *box_in, DWORD flags) {
    d3d8_pe_vol_t *v = (d3d8_pe_vol_t *)This;
    if (!locked || v->locked || !v->dev || v->tex_h == 0u) return D3DERR_INVALIDCALL;
    p_d3d8_box_t box = { 0u, 0u, v->width, v->height, 0u, v->depth };
    uint8_t has_box = 0u;
    if (box_in) {
        if (box_in->Right <= box_in->Left || box_in->Bottom <= box_in->Top ||
            box_in->Back <= box_in->Front || box_in->Right > v->width ||
            box_in->Bottom > v->height || box_in->Back > v->depth) {
            return D3DERR_INVALIDCALL;
        }
        box.left   = box_in->Left;
        box.top    = box_in->Top;
        box.right  = box_in->Right;
        box.bottom = box_in->Bottom;
        box.front  = box_in->Front;
        box.back   = box_in->Back;
        has_box    = 1u;
    }
    uint32_t bw = box.right - box.left;
    uint32_t bh = box.bottom - box.top;
    uint32_t bd = box.back - box.front;
    uint32_t rp = 0u, sp = 0u;
    if (!d3d8_pe_fmt_metrics(v->format, bw, bh, &rp, NULL, &sp) || sp == 0u || bd == 0u) {
        return D3DERR_INVALIDCALL;
    }
    uint32_t total = sp * bd;
    uint8_t *buf = (uint8_t *)bs_wine_patron_calloc(1u, (size_t)total);
    if (!buf) return E_OUTOFMEMORY;

    if ((flags & D3DLOCK_DISCARD) == 0u) {
        int32_t rrc = D3d8RpcTexReadback(v->dev->dev_h, v->tex_h, v->mip, 0u,
                                         has_box ? &box : NULL, buf, rp, sp);
        if (rrc != P_D3D8_OK && (flags & D3DLOCK_READONLY) != 0u) {
            bs_wine_patron_free(buf);
            return d3d8_pe_hr(rrc);
        }
    }
    v->lock_buf         = buf;
    v->lock_row_pitch   = rp;
    v->lock_slice_pitch = sp;
    v->lock_box         = box;
    v->has_lock_box     = has_box;
    v->lock_flags       = flags;
    v->locked           = 1u;
    locked->RowPitch    = (INT)rp;
    locked->SlicePitch  = (INT)sp;
    locked->pBits       = buf;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE vol_unlock_box(IDirect3DVolume8 *This) {
    d3d8_pe_vol_t *v = (d3d8_pe_vol_t *)This;
    if (!v->locked) return D3DERR_INVALIDCALL;
    HRESULT hr = D3D_OK;
    if ((v->lock_flags & D3DLOCK_READONLY) == 0u && v->lock_buf && v->dev && v->tex_h) {
        int32_t rc = D3d8RpcTexUpload(v->dev->dev_h, v->tex_h, v->mip, 0u,
                                      v->has_lock_box ? &v->lock_box : NULL,
                                      v->lock_buf, v->lock_row_pitch, v->lock_slice_pitch);
        hr = d3d8_pe_hr(rc);
    }
    bs_wine_patron_free(v->lock_buf);
    v->lock_buf = NULL;
    v->locked   = 0u;
    return hr;
}

static const IDirect3DVolume8Vtbl kVolVtbl = {
    .QueryInterface  = vol_qi,
    .AddRef          = vol_addref,
    .Release         = vol_release,
    .GetDevice       = vol_get_dev,
    .SetPrivateData  = vol_set_pd,
    .GetPrivateData  = vol_get_pd,
    .FreePrivateData = vol_free_pd,
    .GetContainer    = vol_get_container,
    .GetDesc         = vol_get_desc,
    .LockBox         = vol_lock_box,
    .UnlockBox       = vol_unlock_box,
};

static d3d8_pe_vol_t *vt_ensure_level(d3d8_pe_voltex_t *vt, UINT level) {
    if (!vt || level >= vt->levels) return NULL;
    if (!vt->vols[level]) {
        d3d8_pe_vol_t *v = (d3d8_pe_vol_t *)bs_wine_patron_calloc(1u, sizeof(*v));
        if (!v) return NULL;
        v->iface.lpVtbl = &kVolVtbl;
        v->refcount     = 1;
        v->magic        = D3D8_PE_MAGIC_VOL;
        v->dev          = vt->dev;
        v->container    = (IUnknown *)&vt->iface;
        v->tex_h        = vt->tex_h;
        v->mip          = level;
        v->width        = d3d8_pe_mip_dim(vt->width, level);
        v->height       = d3d8_pe_mip_dim(vt->height, level);
        v->depth        = d3d8_pe_mip_dim(vt->depth, level);
        v->format       = vt->format;
        v->usage        = vt->usage;
        v->pool         = vt->pool;
        vt->vols[level] = v;
    }
    return vt->vols[level];
}

static HRESULT STDMETHODCALLTYPE vt_qi(IDirect3DVolumeTexture8 *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (d3d8_pe_guid_eq(riid, &IID_IUnknown) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DResource8) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DBaseTexture8) ||
        d3d8_pe_guid_eq(riid, &IID_IDirect3DVolumeTexture8)) {
        This->lpVtbl->AddRef(This);
        *ppv = This;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE vt_addref(IDirect3DVolumeTexture8 *This) {
    return (ULONG)InterlockedIncrement(&((d3d8_pe_voltex_t *)This)->refcount);
}

static ULONG STDMETHODCALLTYPE vt_release(IDirect3DVolumeTexture8 *This) {
    d3d8_pe_voltex_t *vt = (d3d8_pe_voltex_t *)This;
    ULONG ref = (ULONG)InterlockedDecrement(&vt->refcount);
    if (ref == 0u) {
        if (vt->vols) {
            for (uint32_t i = 0u; i < vt->levels; i++) vol_free_fields(vt->vols[i]);
            bs_wine_patron_free(vt->vols);
        }
        if (vt->dev && vt->tex_h) (void)D3d8RpcTexDestroy(vt->dev->dev_h, vt->tex_h);
        d3d8_pe_pdata_free_all(&vt->pdata);
        pe_dev_release(vt->dev);
        vt->magic = 0u;
        bs_wine_patron_free(vt);
    }
    return ref;
}

static HRESULT STDMETHODCALLTYPE vt_get_dev(IDirect3DVolumeTexture8 *This, IDirect3DDevice8 **out) {
    d3d8_pe_voltex_t *vt = (d3d8_pe_voltex_t *)This;
    if (!out || !vt->dev) return D3DERR_INVALIDCALL;
    pe_dev_addref(vt->dev);
    *out = &vt->dev->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE vt_set_pd(IDirect3DVolumeTexture8 *This, REFGUID g, const void *d,
                                         DWORD sz, DWORD fl) {
    return d3d8_pe_pdata_set(&((d3d8_pe_voltex_t *)This)->pdata, g, d, sz, fl);
}

static HRESULT STDMETHODCALLTYPE vt_get_pd(IDirect3DVolumeTexture8 *This, REFGUID g, void *d,
                                         DWORD *sz) {
    return d3d8_pe_pdata_get(((d3d8_pe_voltex_t *)This)->pdata, g, d, sz);
}

static HRESULT STDMETHODCALLTYPE vt_free_pd(IDirect3DVolumeTexture8 *This, REFGUID g) {
    return d3d8_pe_pdata_free(&((d3d8_pe_voltex_t *)This)->pdata, g);
}

static DWORD STDMETHODCALLTYPE vt_set_prio(IDirect3DVolumeTexture8 *This, DWORD prio) {
    d3d8_pe_voltex_t *vt = (d3d8_pe_voltex_t *)This;
    DWORD old = vt->priority;
    vt->priority = prio;
    return old;
}

static DWORD STDMETHODCALLTYPE vt_get_prio(IDirect3DVolumeTexture8 *This) {
    return ((d3d8_pe_voltex_t *)This)->priority;
}

static void STDMETHODCALLTYPE vt_preload(IDirect3DVolumeTexture8 *This) { (void)This; }

static D3DRESOURCETYPE STDMETHODCALLTYPE vt_get_type(IDirect3DVolumeTexture8 *This) {
    (void)This;
    return D3DRTYPE_VOLUMETEXTURE;
}

static DWORD STDMETHODCALLTYPE vt_set_lod(IDirect3DVolumeTexture8 *This, DWORD lod) {
    d3d8_pe_voltex_t *vt = (d3d8_pe_voltex_t *)This;
    DWORD old = vt->lod;
    vt->lod = (lod < vt->levels) ? lod : (vt->levels - 1u);
    return old;
}

static DWORD STDMETHODCALLTYPE vt_get_lod(IDirect3DVolumeTexture8 *This) {
    return ((d3d8_pe_voltex_t *)This)->lod;
}

static DWORD STDMETHODCALLTYPE vt_get_level_cnt(IDirect3DVolumeTexture8 *This) {
    return ((d3d8_pe_voltex_t *)This)->levels;
}

static HRESULT STDMETHODCALLTYPE vt_get_level_desc(IDirect3DVolumeTexture8 *This, UINT level,
                                                   D3DVOLUME_DESC *out) {
    d3d8_pe_vol_t *v = vt_ensure_level((d3d8_pe_voltex_t *)This, level);
    return v ? vol_get_desc(&v->iface, out) : D3DERR_INVALIDCALL;
}

static HRESULT STDMETHODCALLTYPE vt_get_vol(IDirect3DVolumeTexture8 *This, UINT level,
                                            IDirect3DVolume8 **out) {
    if (!out) return D3DERR_INVALIDCALL;
    d3d8_pe_vol_t *v = vt_ensure_level((d3d8_pe_voltex_t *)This, level);
    if (!v) return D3DERR_INVALIDCALL;
    v->iface.lpVtbl->AddRef(&v->iface);
    *out = &v->iface;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE vt_lock_box(IDirect3DVolumeTexture8 *This, UINT level,
                                             D3DLOCKED_BOX *locked, const D3DBOX *box,
                                             DWORD flags) {
    d3d8_pe_vol_t *v = vt_ensure_level((d3d8_pe_voltex_t *)This, level);
    return v ? vol_lock_box(&v->iface, locked, box, flags) : D3DERR_INVALIDCALL;
}

static HRESULT STDMETHODCALLTYPE vt_unlock_box(IDirect3DVolumeTexture8 *This, UINT level) {
    d3d8_pe_voltex_t *vt = (d3d8_pe_voltex_t *)This;
    if (level >= vt->levels || !vt->vols[level]) return D3DERR_INVALIDCALL;
    return vol_unlock_box(&vt->vols[level]->iface);
}

static HRESULT STDMETHODCALLTYPE vt_add_dirty(IDirect3DVolumeTexture8 *This, const D3DBOX *b) {
    (void)This;
    (void)b;
    return D3D_OK;
}

static const IDirect3DVolumeTexture8Vtbl kVolTexVtbl = {
    .QueryInterface  = vt_qi,
    .AddRef          = vt_addref,
    .Release         = vt_release,
    .GetDevice       = vt_get_dev,
    .SetPrivateData  = vt_set_pd,
    .GetPrivateData  = vt_get_pd,
    .FreePrivateData = vt_free_pd,
    .SetPriority     = vt_set_prio,
    .GetPriority     = vt_get_prio,
    .PreLoad         = vt_preload,
    .GetType         = vt_get_type,
    .SetLOD          = vt_set_lod,
    .GetLOD          = vt_get_lod,
    .GetLevelCount   = vt_get_level_cnt,
    .GetLevelDesc    = vt_get_level_desc,
    .GetVolumeLevel  = vt_get_vol,
    .LockBox         = vt_lock_box,
    .UnlockBox       = vt_unlock_box,
    .AddDirtyBox     = vt_add_dirty,
};

HRESULT d3d8_pe_create_voltex(d3d8_pe_dev_t *dev, UINT w, UINT h, UINT d, UINT levels,
                              DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                              IDirect3DVolumeTexture8 **out_vt) {
    if (!dev || !out_vt || w == 0u || h == 0u || d == 0u) return D3DERR_INVALIDCALL;
    *out_vt = NULL;
    uint32_t mips = d3d8_pe_mip_count(w, h, d, levels);
    p_d3d8_tex_desc_t td;
    bs_wine_patron_zero(&td, sizeof(td));
    td.rtype        = P_D3D8_RTYPE_VOLUMETEXTURE;
    td.width        = w;
    td.height       = h;
    td.depth        = d;
    td.mip_levels   = mips;
    td.format       = (uint32_t)fmt;
    td.usage        = (uint32_t)usage;
    td.pool         = (uint32_t)pool;
    td.sample_count = 1u;

    uint32_t tex_h = 0u;
    int32_t rc = D3d8RpcTexCreate(dev->dev_h, &td, &tex_h);
    if (rc != P_D3D8_OK || tex_h == 0u) return d3d8_pe_hr(rc);

    d3d8_pe_voltex_t *vt = (d3d8_pe_voltex_t *)bs_wine_patron_calloc(1u, sizeof(*vt));
    d3d8_pe_vol_t **arr  = (d3d8_pe_vol_t **)bs_wine_patron_calloc(mips, sizeof(*arr));
    if (!vt || !arr) {
        bs_wine_patron_free(arr);
        bs_wine_patron_free(vt);
        (void)D3d8RpcTexDestroy(dev->dev_h, tex_h);
        return E_OUTOFMEMORY;
    }
    vt->iface.lpVtbl = &kVolTexVtbl;
    vt->refcount     = 1;
    vt->magic        = D3D8_PE_MAGIC_VOLTEX;
    vt->dev          = dev;
    vt->tex_h        = tex_h;
    vt->width        = w;
    vt->height       = h;
    vt->depth        = d;
    vt->levels       = mips;
    vt->usage        = usage;
    vt->format       = fmt;
    vt->pool         = pool;
    vt->vols         = arr;
    pe_dev_addref(dev);
    *out_vt = &vt->iface;
    return D3D_OK;
}

/* ============================================================================
 * IDirect3DSwapChain8
 * ============================================================================ */

static HRESULT STDMETHODCALLTYPE sc_qi(IDirect3DSwapChain8 *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (d3d8_pe_guid_eq(riid, &IID_IUnknown) || d3d8_pe_guid_eq(riid, &IID_IDirect3DSwapChain8)) {
        This->lpVtbl->AddRef(This);
        *ppv = This;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE sc_addref(IDirect3DSwapChain8 *This) {
    return (ULONG)InterlockedIncrement(&((d3d8_pe_sc_t *)This)->refcount);
}

static ULONG STDMETHODCALLTYPE sc_release(IDirect3DSwapChain8 *This) {
    d3d8_pe_sc_t *sc = (d3d8_pe_sc_t *)This;
    ULONG ref = (ULONG)InterlockedDecrement(&sc->refcount);
    if (ref == 0u) {
        if (sc->bb_surf) {
            if (sc->dev && sc->bb_surf->tex_h) {
                (void)D3d8RpcTexDestroy(sc->dev->dev_h, sc->bb_surf->tex_h);
            }
            surf_free_fields(sc->bb_surf);
        }
        pe_dev_release(sc->dev);
        sc->magic = 0u;
        bs_wine_patron_free(sc);
    }
    return ref;
}

static HRESULT STDMETHODCALLTYPE sc_present(IDirect3DSwapChain8 *This, const RECT *src,
                                            const RECT *dst, HWND wnd, const RGNDATA *dirty) {
    d3d8_pe_sc_t *sc = (d3d8_pe_sc_t *)This;
    (void)wnd;
    (void)dirty;
    if (!sc->dev) return D3DERR_INVALIDCALL;
    if (sc->bb_surf && sc->dev->bb_surf && sc->bb_surf->tex_h != sc->dev->bb_surf->tex_h) {
        (void)D3d8RpcTexCopy(sc->dev->dev_h, sc->bb_surf->tex_h, 0u, 0u, NULL,
                             sc->dev->bb_surf->tex_h, 0u, 0u, 0u, 0u, 0u);
    }
    p_d3d8_rect_t sr, dr;
    if (src) { sr.left = src->left; sr.top = src->top; sr.right = src->right; sr.bottom = src->bottom; }
    if (dst) { dr.left = dst->left; dr.top = dst->top; dr.right = dst->right; dr.bottom = dst->bottom; }
    return d3d8_pe_hr(D3d8RpcPresent(sc->dev->dev_h, src ? &sr : NULL, dst ? &dr : NULL));
}

static HRESULT STDMETHODCALLTYPE sc_get_bb(IDirect3DSwapChain8 *This, UINT idx,
                                           D3DBACKBUFFER_TYPE type, IDirect3DSurface8 **out) {
    d3d8_pe_sc_t *sc = (d3d8_pe_sc_t *)This;
    (void)type;
    if (!out || idx > 0u || !sc->bb_surf) return D3DERR_INVALIDCALL;
    sc->bb_surf->iface.lpVtbl->AddRef(&sc->bb_surf->iface);
    *out = &sc->bb_surf->iface;
    return D3D_OK;
}

static const IDirect3DSwapChain8Vtbl kScVtbl = {
    .QueryInterface = sc_qi,
    .AddRef         = sc_addref,
    .Release        = sc_release,
    .Present        = sc_present,
    .GetBackBuffer  = sc_get_bb,
};

HRESULT d3d8_pe_create_swapchain(d3d8_pe_dev_t *dev, D3DPRESENT_PARAMETERS *pp,
                                 IDirect3DSwapChain8 **out_sc) {
    if (!dev || !pp || !out_sc) return D3DERR_INVALIDCALL;
    *out_sc = NULL;
    uint32_t w = pp->BackBufferWidth  ? pp->BackBufferWidth  : dev->pp.BackBufferWidth;
    uint32_t h = pp->BackBufferHeight ? pp->BackBufferHeight : dev->pp.BackBufferHeight;
    D3DFORMAT fmt = (pp->BackBufferFormat != D3DFMT_UNKNOWN) ? pp->BackBufferFormat
                                                             : dev->pp.BackBufferFormat;
    uint32_t samples = (pp->MultiSampleType <= 1u) ? 1u : (uint32_t)pp->MultiSampleType;

    p_d3d8_tex_desc_t td;
    bs_wine_patron_zero(&td, sizeof(td));
    td.rtype        = P_D3D8_RTYPE_SURFACE;
    td.width        = w;
    td.height       = h;
    td.depth        = 1u;
    td.mip_levels   = 1u;
    td.format       = (uint32_t)fmt;
    td.usage        = P_D3D8_USAGE_RENDERTARGET;
    td.pool         = P_D3D8_POOL_DEFAULT;
    td.sample_count = samples;

    uint32_t tex_h = 0u;
    int32_t rc = D3d8RpcTexCreate(dev->dev_h, &td, &tex_h);
    if (rc != P_D3D8_OK || tex_h == 0u) return d3d8_pe_hr(rc);

    d3d8_pe_sc_t *sc = (d3d8_pe_sc_t *)bs_wine_patron_calloc(1u, sizeof(*sc));
    if (!sc) {
        (void)D3d8RpcTexDestroy(dev->dev_h, tex_h);
        return E_OUTOFMEMORY;
    }
    if (d3d8_pe_create_surface(dev, (IUnknown *)&sc->iface, tex_h, 0u, 0u, 0u, w, h, fmt,
                               D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, pp->MultiSampleType,
                               &sc->bb_surf) != D3D_OK) {
        bs_wine_patron_free(sc);
        (void)D3d8RpcTexDestroy(dev->dev_h, tex_h);
        return E_OUTOFMEMORY;
    }
    sc->iface.lpVtbl = &kScVtbl;
    sc->refcount     = 1;
    sc->magic        = D3D8_PE_MAGIC_SC;
    sc->dev          = dev;
    sc->pp           = *pp;
    pe_dev_addref(dev);
    *out_sc = &sc->iface;
    return D3D_OK;
}

/* ---- Texture Handle Extraction ---- */

uint32_t d3d8_pe_tex_extract_handle(IDirect3DBaseTexture8 *tex) {
    uint32_t h = 0u;
    d3d8_pe_tex_extract_meta(tex, &h, NULL, NULL);
    return h;
}

void d3d8_pe_tex_extract_meta(IDirect3DBaseTexture8 *tex, uint32_t *out_h,
                              uint32_t *out_levels, uint32_t *out_slices) {
    if (out_h)      *out_h      = 0u;
    if (out_levels) *out_levels = 0u;
    if (out_slices) *out_slices = 0u;
    if (!tex) return;
    const d3d8_pe_tex_t *t = (const d3d8_pe_tex_t *)tex;
    if (t->magic == D3D8_PE_MAGIC_TEX) {
        if (out_h)      *out_h      = t->tex_h;
        if (out_levels) *out_levels = t->levels;
        if (out_slices) *out_slices = 1u;
    } else if (t->magic == D3D8_PE_MAGIC_CUBE) {
        const d3d8_pe_cube_t *c = (const d3d8_pe_cube_t *)tex;
        if (out_h)      *out_h      = c->tex_h;
        if (out_levels) *out_levels = c->levels;
        if (out_slices) *out_slices = 6u;
    } else if (t->magic == D3D8_PE_MAGIC_VOLTEX) {
        const d3d8_pe_voltex_t *vt = (const d3d8_pe_voltex_t *)tex;
        if (out_h)      *out_h      = vt->tex_h;
        if (out_levels) *out_levels = vt->levels;
        if (out_slices) *out_slices = 1u;
    }
}
