/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_conv.cpp
 * Freestanding C++20 Win32 <-> Wire conversion helpers for 32-bit i386 d3d8.dll.
 */
#include "d3d8_pe_conv.hpp"

namespace d3d8::pe {
namespace {

template <typename T>
void zero_pod(T &v) noexcept {
    auto *p = reinterpret_cast<volatile uint8_t *>(&v);
    for (size_t i = 0u; i < sizeof(T); ++i) p[i] = 0u;
}

} // namespace

void pp_to_wire(const D3DPRESENT_PARAMETERS &in, HWND focus_wnd,
                p_d3d8_wire_pp_t &out) noexcept {
    zero_pod(out);
    out.bb_width = in.BackBufferWidth;
    out.bb_height = in.BackBufferHeight;
    out.bb_format = static_cast<uint32_t>(in.BackBufferFormat);
    out.bb_count = in.BackBufferCount;
    out.msaa_type = static_cast<uint32_t>(in.MultiSampleType);
    out.swap_effect = static_cast<uint32_t>(in.SwapEffect);
    out.windowed = in.Windowed ? 1u : 0u;
    out.auto_ds = in.EnableAutoDepthStencil ? 1u : 0u;
    out.auto_ds_fmt = static_cast<uint32_t>(in.AutoDepthStencilFormat);
    out.flags = in.Flags;
    out.refresh_hz = in.FullScreen_RefreshRateInHz;
    out.present_interval = in.FullScreen_PresentationInterval;
    HWND wnd = in.hDeviceWindow ? in.hDeviceWindow : focus_wnd;
    out.hwnd = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(wnd));
}

void pp_from_wire(const p_d3d8_wire_pp_t &in, D3DPRESENT_PARAMETERS &out) noexcept {
    out.BackBufferWidth = in.bb_width;
    out.BackBufferHeight = in.bb_height;
    out.BackBufferFormat = static_cast<D3DFORMAT>(in.bb_format);
    out.BackBufferCount = in.bb_count;
    out.MultiSampleType = static_cast<D3DMULTISAMPLE_TYPE>(in.msaa_type);
    out.SwapEffect = static_cast<D3DSWAPEFFECT>(in.swap_effect);
    out.Windowed = in.windowed ? TRUE : FALSE;
    out.EnableAutoDepthStencil = in.auto_ds ? TRUE : FALSE;
    out.AutoDepthStencilFormat = static_cast<D3DFORMAT>(in.auto_ds_fmt);
    out.Flags = in.flags;
    out.FullScreen_RefreshRateInHz = in.refresh_hz;
    out.FullScreen_PresentationInterval = in.present_interval;
}

void caps_from_wire(const p_d3d8_wire_caps_rep_t &w, D3DCAPS8 &c) noexcept {
    zero_pod(c);
    c.DeviceType = static_cast<D3DDEVTYPE>(w.dev_type);
    c.AdapterOrdinal = w.adapter;
    c.Caps = w.caps;
    c.Caps2 = w.caps2;
    c.PresentationIntervals = D3DPRESENT_INTERVAL_ONE | D3DPRESENT_INTERVAL_IMMEDIATE;
    c.CursorCaps = D3DCURSORCAPS_COLOR;
    c.DevCaps = w.dev_caps;
    c.PrimitiveMiscCaps = w.prim_misc_caps;
    c.RasterCaps = w.raster_caps;
    c.ZCmpCaps = w.zcmp_caps;
    c.SrcBlendCaps = w.src_blend_caps;
    c.DestBlendCaps = w.dst_blend_caps;
    c.AlphaCmpCaps = w.alpha_cmp_caps;
    c.ShadeCaps = w.shade_caps;
    c.TextureCaps = w.tex_caps;
    c.TextureFilterCaps = w.tex_filter_caps;
    c.CubeTextureFilterCaps = w.cube_filter_caps;
    c.VolumeTextureFilterCaps = w.vol_filter_caps;
    c.TextureAddressCaps = w.tex_addr_caps;
    c.VolumeTextureAddressCaps = w.vol_addr_caps;
    c.LineCaps = w.line_caps;
    c.MaxTextureWidth = w.max_tex_w;
    c.MaxTextureHeight = w.max_tex_h;
    c.MaxVolumeExtent = w.max_vol_ext;
    c.MaxTextureRepeat = w.max_tex_repeat;
    c.MaxTextureAspectRatio = w.max_tex_aspect;
    c.MaxAnisotropy = w.max_aniso;
    c.MaxVertexW = w.max_vertex_w;
    c.StencilCaps = w.stencil_caps;
    c.FVFCaps = w.fvf_caps;
    c.TextureOpCaps = w.tex_op_caps;
    c.MaxTextureBlendStages = w.max_tex_blend_stages;
    c.MaxSimultaneousTextures = w.max_simul_tex;
    c.VertexProcessingCaps = w.vtx_proc_caps;
    c.MaxActiveLights = w.max_active_lights;
    c.MaxUserClipPlanes = w.max_clip_planes;
    c.MaxVertexBlendMatrices = w.max_vtx_blend_mats;
    c.MaxVertexBlendMatrixIndex = w.max_vtx_blend_idx;
    c.MaxPointSize = w.max_point_size;
    c.MaxPrimitiveCount = w.max_prim_count;
    c.MaxVertexIndex = w.max_vertex_index;
    c.MaxStreams = w.max_streams;
    c.MaxStreamStride = w.max_stream_stride;
    c.VertexShaderVersion = w.vs_version;
    c.MaxVertexShaderConst = w.max_vs_consts;
    c.PixelShaderVersion = w.ps_version;
    c.MaxPixelShaderValue = w.max_ps_value;
}

void present_to_wire(uint32_t dev_h, uint32_t sc_h, const RECT *src, const RECT *dst,
                     HWND override_wnd, p_d3d8_wire_present_req_t &out) noexcept {
    zero_pod(out);
    out.dev_h = dev_h;
    out.sc_h = sc_h;
    if (src) {
        out.has_src_rect = 1u;
        out.src_rect = {src->left, src->top, src->right, src->bottom};
    }
    if (dst) {
        out.has_dst_rect = 1u;
        out.dst_rect = {dst->left, dst->top, dst->right, dst->bottom};
    }
    out.override_hwnd = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(override_wnd));
}

} // namespace d3d8::pe
