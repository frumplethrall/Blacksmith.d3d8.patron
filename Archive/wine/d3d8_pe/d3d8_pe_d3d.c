/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_d3d.c
 * Pure-C23 IDirect3D8 COM implementation over D3d8Rpc* (bs-patron-winegen).
 * Zero user32.dll imports, zero CRT memory/heap imports.
 */
#ifndef CONST_VTABLE
#define CONST_VTABLE
#endif

#include "d3d8_pe_internal.h"

#define D3D8_PE_MAX_MODES 64u

void d3d8_pe_fill_caps(D3DCAPS8 *dst, const p_d3d8_caps_t *src, UINT adapter, D3DDEVTYPE dev_type) {
    bs_wine_patron_zero(dst, sizeof(*dst));
    dst->DeviceType                = dev_type;
    dst->AdapterOrdinal            = adapter;
    dst->Caps                      = src->caps;
    dst->Caps2                     = src->caps2;
    dst->Caps3                     = src->caps3;
    dst->PresentationIntervals     = src->presentation_intervals;
    dst->CursorCaps                = src->cursor_caps;
    dst->DevCaps                   = src->dev_caps;
    dst->PrimitiveMiscCaps         = src->primitive_misc_caps;
    dst->RasterCaps                = src->raster_caps;
    dst->ZCmpCaps                  = src->z_cmp_caps;
    dst->SrcBlendCaps              = src->src_blend_caps;
    dst->DestBlendCaps             = src->dest_blend_caps;
    dst->AlphaCmpCaps              = src->alpha_cmp_caps;
    dst->ShadeCaps                 = src->shade_caps;
    dst->TextureCaps               = src->texture_caps;
    dst->TextureFilterCaps         = src->texture_filter_caps;
    dst->CubeTextureFilterCaps     = src->cube_texture_filter_caps;
    dst->VolumeTextureFilterCaps   = src->volume_texture_filter_caps;
    dst->TextureAddressCaps        = src->texture_address_caps;
    dst->VolumeTextureAddressCaps  = src->volume_texture_address_caps;
    dst->LineCaps                  = src->line_caps;
    dst->MaxTextureWidth           = src->max_texture_width;
    dst->MaxTextureHeight          = src->max_texture_height;
    dst->MaxVolumeExtent           = src->max_volume_extent;
    dst->MaxTextureRepeat          = src->max_texture_repeat;
    dst->MaxTextureAspectRatio     = src->max_texture_aspect_ratio;
    dst->MaxAnisotropy             = src->max_anisotropy;
    dst->MaxVertexW                = src->max_vertex_w;
    dst->GuardBandLeft             = src->guard_band_left;
    dst->GuardBandTop              = src->guard_band_top;
    dst->GuardBandRight            = src->guard_band_right;
    dst->GuardBandBottom           = src->guard_band_bottom;
    dst->ExtentsAdjust             = src->extents_adjust;
    dst->StencilCaps               = src->stencil_caps;
    dst->FVFCaps                   = src->fvf_caps;
    dst->TextureOpCaps             = src->texture_op_caps;
    dst->MaxTextureBlendStages     = src->max_texture_blend_stages;
    dst->MaxSimultaneousTextures   = src->max_simultaneous_textures;
    dst->VertexProcessingCaps      = src->vertex_processing_caps;
    dst->MaxActiveLights           = src->max_active_lights;
    dst->MaxUserClipPlanes         = src->max_user_clip_planes;
    dst->MaxVertexBlendMatrices    = src->max_vertex_blend_matrices;
    dst->MaxVertexBlendMatrixIndex = src->max_vertex_blend_matrix_index;
    dst->MaxPointSize              = src->max_point_size;
    dst->MaxPrimitiveCount         = src->max_primitive_count;
    dst->MaxVertexIndex            = src->max_vertex_index;
    dst->MaxStreams                = src->max_streams;
    dst->MaxStreamStride           = src->max_stream_stride;
    dst->VertexShaderVersion       = src->vertex_shader_version;
    dst->MaxVertexShaderConst      = src->max_vertex_shader_const;
    dst->PixelShaderVersion        = src->pixel_shader_version;
    dst->MaxPixelShaderValue       = src->max_pixel_shader_value;
}

void d3d8_pe_pack_pp(p_d3d8_present_params_t *dst, const D3DPRESENT_PARAMETERS *src,
                     DWORD behavior_flags) {
    bs_wine_patron_zero(dst, sizeof(*dst));
    dst->backbuffer_width      = (uint32_t)src->BackBufferWidth;
    dst->backbuffer_height     = (uint32_t)src->BackBufferHeight;
    dst->backbuffer_format     = (uint32_t)src->BackBufferFormat;
    dst->backbuffer_count      = (uint32_t)src->BackBufferCount;
    dst->multisample_type      = (uint32_t)src->MultiSampleType;
    dst->swap_effect           = (uint32_t)src->SwapEffect;
    dst->windowed              = src->Windowed ? 1u : 0u;
    dst->enable_auto_ds        = src->EnableAutoDepthStencil ? 1u : 0u;
    dst->auto_ds_format        = (uint32_t)src->AutoDepthStencilFormat;
    dst->flags                 = (uint32_t)src->Flags;
    dst->fullscreen_refresh_hz = (uint32_t)src->FullScreen_RefreshRateInHz;
    dst->presentation_interval = (uint32_t)src->FullScreen_PresentationInterval;
    dst->behavior_flags        = (uint32_t)behavior_flags;
}

/* ---- IDirect3D8 Methods ---- */

static HRESULT STDMETHODCALLTYPE d3d_qi(IDirect3D8 *This, REFIID riid, void **ppv) {
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (d3d8_pe_guid_eq(riid, &IID_IUnknown) || d3d8_pe_guid_eq(riid, &IID_IDirect3D8)) {
        This->lpVtbl->AddRef(This);
        *ppv = This;
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE d3d_addref(IDirect3D8 *This) {
    return (ULONG)InterlockedIncrement(&((d3d8_pe_d3d_t *)This)->refcount);
}

static ULONG STDMETHODCALLTYPE d3d_release(IDirect3D8 *This) {
    d3d8_pe_d3d_t *d = (d3d8_pe_d3d_t *)This;
    ULONG ref = (ULONG)InterlockedDecrement(&d->refcount);
    if (ref == 0u) {
        d->magic = 0u;
        bs_wine_patron_free(d);
    }
    return ref;
}

static HRESULT STDMETHODCALLTYPE d3d_reg_sw(IDirect3D8 *This, void *init_fn) {
    (void)This;
    (void)init_fn;
    return D3DERR_NOTAVAILABLE;
}

static UINT STDMETHODCALLTYPE d3d_get_adapter_count(IDirect3D8 *This) {
    (void)This;
    return 1u;
}

static HRESULT STDMETHODCALLTYPE d3d_get_adapter_id(IDirect3D8 *This, UINT adapter, DWORD flags,
                                                    D3DADAPTER_IDENTIFIER8 *out_id) {
    (void)This;
    (void)flags;
    if (adapter != D3DADAPTER_DEFAULT || !out_id) return D3DERR_INVALIDCALL;
    p_d3d8_adapter_id_t aid;
    bs_wine_patron_zero(&aid, sizeof(aid));
    int32_t rc = D3d8RpcGetAdapterId(&aid, (uint32_t)sizeof(aid));
    if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);

    bs_wine_patron_zero(out_id, sizeof(*out_id));
    d3d8_pe_copy_str(out_id->Driver, sizeof(out_id->Driver), aid.driver);
    d3d8_pe_copy_str(out_id->Description, sizeof(out_id->Description), aid.description);
    out_id->DriverVersion.HighPart = (LONG)aid.driver_ver_high;
    out_id->DriverVersion.LowPart  = (DWORD)aid.driver_ver_low;
    out_id->VendorId               = aid.vendor_id;
    out_id->DeviceId               = aid.device_id;
    out_id->SubSysId               = aid.subsys_id;
    out_id->Revision               = aid.revision;
    bs_wine_patron_copy(&out_id->DeviceIdentifier, aid.guid, sizeof(aid.guid));
    out_id->WHQLLevel              = aid.whql_level;
    return D3D_OK;
}

static UINT STDMETHODCALLTYPE d3d_get_mode_count(IDirect3D8 *This, UINT adapter) {
    (void)This;
    if (adapter != D3DADAPTER_DEFAULT) return 0u;
    uint32_t cnt = 0u;
    if (D3d8RpcEnumModes(NULL, 0u, &cnt) != P_D3D8_OK) return 0u;
    return (UINT)cnt;
}

static HRESULT STDMETHODCALLTYPE d3d_enum_modes(IDirect3D8 *This, UINT adapter, UINT mode_idx,
                                                D3DDISPLAYMODE *out_mode) {
    (void)This;
    if (adapter != D3DADAPTER_DEFAULT || !out_mode) return D3DERR_INVALIDCALL;
    p_d3d8_display_mode_t modes[D3D8_PE_MAX_MODES];
    bs_wine_patron_zero(modes, sizeof(modes));
    uint32_t cnt = 0u;
    int32_t rc = D3d8RpcEnumModes(modes, D3D8_PE_MAX_MODES, &cnt);
    if (rc != P_D3D8_OK || mode_idx >= cnt || mode_idx >= D3D8_PE_MAX_MODES) {
        return D3DERR_INVALIDCALL;
    }
    out_mode->Width       = modes[mode_idx].width;
    out_mode->Height      = modes[mode_idx].height;
    out_mode->RefreshRate = modes[mode_idx].refresh_rate;
    out_mode->Format      = (D3DFORMAT)modes[mode_idx].format;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE d3d_get_disp_mode(IDirect3D8 *This, UINT adapter,
                                                   D3DDISPLAYMODE *out_mode) {
    (void)This;
    if (adapter != D3DADAPTER_DEFAULT || !out_mode) return D3DERR_INVALIDCALL;
    p_d3d8_display_mode_t modes[4];
    bs_wine_patron_zero(modes, sizeof(modes));
    uint32_t cnt = 0u;
    int32_t rc = D3d8RpcEnumModes(modes, 4u, &cnt);
    if (rc != P_D3D8_OK || cnt == 0u) {
        out_mode->Width       = 1280u;
        out_mode->Height      = 720u;
        out_mode->RefreshRate = 60u;
        out_mode->Format      = D3DFMT_X8R8G8B8;
        return D3D_OK;
    }
    out_mode->Width       = modes[0].width;
    out_mode->Height      = modes[0].height;
    out_mode->RefreshRate = modes[0].refresh_rate;
    out_mode->Format      = (D3DFORMAT)modes[0].format;
    return D3D_OK;
}

static HRESULT STDMETHODCALLTYPE d3d_check_dev_type(IDirect3D8 *This, UINT adapter,
                                                    D3DDEVTYPE check_type, D3DFORMAT disp_fmt,
                                                    D3DFORMAT bb_fmt, WINBOOL windowed) {
    (void)This;
    if (adapter != D3DADAPTER_DEFAULT) return D3DERR_INVALIDCALL;
    if (check_type != D3DDEVTYPE_HAL && check_type != D3DDEVTYPE_REF) return D3DERR_NOTAVAILABLE;
    return d3d8_pe_hr(D3d8RpcCheckDeviceType((uint32_t)disp_fmt, (uint32_t)bb_fmt,
                                             windowed ? 1u : 0u));
}

static HRESULT STDMETHODCALLTYPE d3d_check_dev_fmt(IDirect3D8 *This, UINT adapter,
                                                   D3DDEVTYPE dev_type, D3DFORMAT adapter_fmt,
                                                   DWORD usage, D3DRESOURCETYPE rtype,
                                                   D3DFORMAT check_fmt) {
    (void)This;
    if (adapter != D3DADAPTER_DEFAULT) return D3DERR_INVALIDCALL;
    if (dev_type != D3DDEVTYPE_HAL && dev_type != D3DDEVTYPE_REF) return D3DERR_NOTAVAILABLE;
    return d3d8_pe_hr(D3d8RpcCheckDeviceFormat((uint32_t)adapter_fmt, (uint32_t)usage,
                                               (uint32_t)rtype, (uint32_t)check_fmt));
}

static HRESULT STDMETHODCALLTYPE d3d_check_msaa(IDirect3D8 *This, UINT adapter, D3DDEVTYPE dev_type,
                                                D3DFORMAT surf_fmt, WINBOOL windowed,
                                                D3DMULTISAMPLE_TYPE msaa) {
    (void)This;
    (void)windowed;
    if (adapter != D3DADAPTER_DEFAULT) return D3DERR_INVALIDCALL;
    if (dev_type != D3DDEVTYPE_HAL && dev_type != D3DDEVTYPE_REF) return D3DERR_NOTAVAILABLE;
    return d3d8_pe_hr(D3d8RpcCheckMultisample((uint32_t)surf_fmt, (uint32_t)msaa));
}

static HRESULT STDMETHODCALLTYPE d3d_check_ds(IDirect3D8 *This, UINT adapter, D3DDEVTYPE dev_type,
                                              D3DFORMAT adapter_fmt, D3DFORMAT rt_fmt,
                                              D3DFORMAT ds_fmt) {
    (void)This;
    if (adapter != D3DADAPTER_DEFAULT) return D3DERR_INVALIDCALL;
    if (dev_type != D3DDEVTYPE_HAL && dev_type != D3DDEVTYPE_REF) return D3DERR_NOTAVAILABLE;
    return d3d8_pe_hr(D3d8RpcCheckDepthStencil((uint32_t)adapter_fmt, (uint32_t)rt_fmt,
                                               (uint32_t)ds_fmt));
}

static HRESULT STDMETHODCALLTYPE d3d_get_caps(IDirect3D8 *This, UINT adapter, D3DDEVTYPE dev_type,
                                              D3DCAPS8 *out_caps) {
    (void)This;
    if (adapter != D3DADAPTER_DEFAULT || !out_caps) return D3DERR_INVALIDCALL;
    if (dev_type != D3DDEVTYPE_HAL && dev_type != D3DDEVTYPE_REF) return D3DERR_NOTAVAILABLE;
    p_d3d8_caps_t c;
    bs_wine_patron_zero(&c, sizeof(c));
    int32_t rc = D3d8RpcGetCaps(&c, (uint32_t)sizeof(c));
    if (rc != P_D3D8_OK) return d3d8_pe_hr(rc);
    d3d8_pe_fill_caps(out_caps, &c, adapter, dev_type);
    return D3D_OK;
}

static HMONITOR STDMETHODCALLTYPE d3d_get_monitor(IDirect3D8 *This, UINT adapter) {
    (void)This;
    return (adapter == D3DADAPTER_DEFAULT) ? (HMONITOR)(uintptr_t)1u : NULL;
}

static HRESULT STDMETHODCALLTYPE d3d_create_device(IDirect3D8 *This, UINT adapter,
                                                   D3DDEVTYPE dev_type, HWND focus_wnd,
                                                   DWORD behavior_flags,
                                                   D3DPRESENT_PARAMETERS *pp,
                                                   IDirect3DDevice8 **out_dev) {
    if (!out_dev) return D3DERR_INVALIDCALL;
    *out_dev = NULL;
    if (adapter != D3DADAPTER_DEFAULT || !pp) return D3DERR_INVALIDCALL;
    if (dev_type != D3DDEVTYPE_HAL && dev_type != D3DDEVTYPE_REF) return D3DERR_NOTAVAILABLE;
    return d3d8_pe_create_device((d3d8_pe_d3d_t *)This, adapter, dev_type, focus_wnd,
                                 behavior_flags, pp, out_dev);
}

static const IDirect3D8Vtbl kD3dVtbl = {
    .QueryInterface               = d3d_qi,
    .AddRef                       = d3d_addref,
    .Release                      = d3d_release,
    .RegisterSoftwareDevice       = d3d_reg_sw,
    .GetAdapterCount              = d3d_get_adapter_count,
    .GetAdapterIdentifier         = d3d_get_adapter_id,
    .GetAdapterModeCount          = d3d_get_mode_count,
    .EnumAdapterModes             = d3d_enum_modes,
    .GetAdapterDisplayMode        = d3d_get_disp_mode,
    .CheckDeviceType              = d3d_check_dev_type,
    .CheckDeviceFormat            = d3d_check_dev_fmt,
    .CheckDeviceMultiSampleType   = d3d_check_msaa,
    .CheckDepthStencilMatch       = d3d_check_ds,
    .GetDeviceCaps                = d3d_get_caps,
    .GetAdapterMonitor            = d3d_get_monitor,
    .CreateDevice                 = d3d_create_device,
};

IDirect3D8 *d3d8_pe_create_d3d(void) {
    d3d8_pe_d3d_t *d = (d3d8_pe_d3d_t *)bs_wine_patron_calloc(1u, sizeof(*d));
    if (!d) return NULL;
    d->iface.lpVtbl = &kD3dVtbl;
    d->refcount     = 1;
    d->magic        = D3D8_PE_MAGIC_D3D;
    return &d->iface;
}
