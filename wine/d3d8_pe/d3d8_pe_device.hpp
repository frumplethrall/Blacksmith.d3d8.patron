/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_device.hpp
 * Freestanding C++20 IDirect3DDevice8 COM shell (97-slot Microsoft i386 vtable).
 */
#ifndef D3D8_PE_DEVICE_HPP
#define D3D8_PE_DEVICE_HPP

#include "d3d8_pe_bridge.hpp"
#include "d3d8_pe_com.hpp"

#include <cstdint>

namespace d3d8::pe {

struct DeviceInit {
    IDirect3D8           *d3d;
    uint32_t              sdk_version;
    uint32_t              adapter;
    D3DDEVTYPE            dev_type;
    HWND                  focus_wnd;
    DWORD                 behavior_flags;
    uint32_t              dev_h;
    uint32_t              sc_h;
    uint32_t              bb_h;
    uint32_t              ds_h;
    D3DPRESENT_PARAMETERS pp;
};

class DeviceObject final : public ComObject<IDirect3DDevice8, DeviceObject> {
public:
    static inline constexpr const GUID &kIid = kIidD3DDevice8;

    explicit DeviceObject(const DeviceInit &init) noexcept;
    ~DeviceObject() noexcept;

    HRESULT STDMETHODCALLTYPE TestCooperativeLevel() override;
    UINT    STDMETHODCALLTYPE GetAvailableTextureMem() override;
    HRESULT STDMETHODCALLTYPE ResourceManagerDiscardBytes(DWORD bytes) override;
    HRESULT STDMETHODCALLTYPE GetDirect3D(IDirect3D8 **out_d3d) override;
    HRESULT STDMETHODCALLTYPE GetDeviceCaps(D3DCAPS8 *out_caps) override;
    HRESULT STDMETHODCALLTYPE GetDisplayMode(D3DDISPLAYMODE *out_mode) override;
    HRESULT STDMETHODCALLTYPE GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS *p) override;
    HRESULT STDMETHODCALLTYPE SetCursorProperties(UINT hx, UINT hy,
                                                  IDirect3DSurface8 *bmp) override;
    void    STDMETHODCALLTYPE SetCursorPosition(UINT x, UINT y, DWORD flags) override;
    WINBOOL STDMETHODCALLTYPE ShowCursor(WINBOOL show) override;
    HRESULT STDMETHODCALLTYPE CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS *pp,
                                                        IDirect3DSwapChain8 **out_sc) override;
    HRESULT STDMETHODCALLTYPE Reset(D3DPRESENT_PARAMETERS *pp) override;
    HRESULT STDMETHODCALLTYPE Present(const RECT *src, const RECT *dst, HWND override_wnd,
                                      const RGNDATA *dirty) override;
    HRESULT STDMETHODCALLTYPE GetBackBuffer(UINT idx, D3DBACKBUFFER_TYPE type,
                                            IDirect3DSurface8 **out_surf) override;
    HRESULT STDMETHODCALLTYPE GetRasterStatus(D3DRASTER_STATUS *out_status) override;
    void    STDMETHODCALLTYPE SetGammaRamp(DWORD flags, const D3DGAMMARAMP *ramp) override;
    void    STDMETHODCALLTYPE GetGammaRamp(D3DGAMMARAMP *out_ramp) override;
    HRESULT STDMETHODCALLTYPE CreateTexture(UINT w, UINT h, UINT lvls, DWORD usage, D3DFORMAT fmt,
                                            D3DPOOL pool, IDirect3DTexture8 **out) override;
    HRESULT STDMETHODCALLTYPE CreateVolumeTexture(UINT w, UINT h, UINT d, UINT lvls, DWORD usage,
                                                  D3DFORMAT fmt, D3DPOOL pool,
                                                  IDirect3DVolumeTexture8 **out) override;
    HRESULT STDMETHODCALLTYPE CreateCubeTexture(UINT edge, UINT lvls, DWORD usage, D3DFORMAT fmt,
                                                D3DPOOL pool,
                                                IDirect3DCubeTexture8 **out) override;
    HRESULT STDMETHODCALLTYPE CreateVertexBuffer(UINT len, DWORD usage, DWORD fvf, D3DPOOL pool,
                                                 IDirect3DVertexBuffer8 **out) override;
    HRESULT STDMETHODCALLTYPE CreateIndexBuffer(UINT len, DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                                                IDirect3DIndexBuffer8 **out) override;
    HRESULT STDMETHODCALLTYPE CreateRenderTarget(UINT w, UINT h, D3DFORMAT fmt,
                                                 D3DMULTISAMPLE_TYPE ms, WINBOOL lockable,
                                                 IDirect3DSurface8 **out) override;
    HRESULT STDMETHODCALLTYPE CreateDepthStencilSurface(UINT w, UINT h, D3DFORMAT fmt,
                                                        D3DMULTISAMPLE_TYPE ms,
                                                        IDirect3DSurface8 **out) override;
    HRESULT STDMETHODCALLTYPE CreateImageSurface(UINT w, UINT h, D3DFORMAT fmt,
                                                 IDirect3DSurface8 **out) override;
    HRESULT STDMETHODCALLTYPE CopyRects(IDirect3DSurface8 *src, const RECT *rects, UINT n,
                                        IDirect3DSurface8 *dst, const POINT *pts) override;
    HRESULT STDMETHODCALLTYPE UpdateTexture(IDirect3DBaseTexture8 *src,
                                            IDirect3DBaseTexture8 *dst) override;
    HRESULT STDMETHODCALLTYPE GetFrontBuffer(IDirect3DSurface8 *dst) override;
    HRESULT STDMETHODCALLTYPE SetRenderTarget(IDirect3DSurface8 *rt,
                                              IDirect3DSurface8 *ds) override;
    HRESULT STDMETHODCALLTYPE GetRenderTarget(IDirect3DSurface8 **out_rt) override;
    HRESULT STDMETHODCALLTYPE GetDepthStencilSurface(IDirect3DSurface8 **out_ds) override;
    HRESULT STDMETHODCALLTYPE BeginScene() override;
    HRESULT STDMETHODCALLTYPE EndScene() override;
    HRESULT STDMETHODCALLTYPE Clear(DWORD n, const D3DRECT *rects, DWORD flags, D3DCOLOR color,
                                    float z, DWORD stencil) override;
    HRESULT STDMETHODCALLTYPE SetTransform(D3DTRANSFORMSTATETYPE st, const D3DMATRIX *m) override;
    HRESULT STDMETHODCALLTYPE GetTransform(D3DTRANSFORMSTATETYPE st, D3DMATRIX *m) override;
    HRESULT STDMETHODCALLTYPE MultiplyTransform(D3DTRANSFORMSTATETYPE st,
                                                const D3DMATRIX *m) override;
    HRESULT STDMETHODCALLTYPE SetViewport(const D3DVIEWPORT8 *vp) override;
    HRESULT STDMETHODCALLTYPE GetViewport(D3DVIEWPORT8 *vp) override;
    HRESULT STDMETHODCALLTYPE SetMaterial(const D3DMATERIAL8 *mat) override;
    HRESULT STDMETHODCALLTYPE GetMaterial(D3DMATERIAL8 *mat) override;
    HRESULT STDMETHODCALLTYPE SetLight(DWORD idx, const D3DLIGHT8 *light) override;
    HRESULT STDMETHODCALLTYPE GetLight(DWORD idx, D3DLIGHT8 *light) override;
    HRESULT STDMETHODCALLTYPE LightEnable(DWORD idx, WINBOOL enable) override;
    HRESULT STDMETHODCALLTYPE GetLightEnable(DWORD idx, WINBOOL *enable) override;
    HRESULT STDMETHODCALLTYPE SetClipPlane(DWORD idx, const float *plane) override;
    HRESULT STDMETHODCALLTYPE GetClipPlane(DWORD idx, float *plane) override;
    HRESULT STDMETHODCALLTYPE SetRenderState(D3DRENDERSTATETYPE st, DWORD val) override;
    HRESULT STDMETHODCALLTYPE GetRenderState(D3DRENDERSTATETYPE st, DWORD *val) override;
    HRESULT STDMETHODCALLTYPE BeginStateBlock() override;
    HRESULT STDMETHODCALLTYPE EndStateBlock(DWORD *token) override;
    HRESULT STDMETHODCALLTYPE ApplyStateBlock(DWORD token) override;
    HRESULT STDMETHODCALLTYPE CaptureStateBlock(DWORD token) override;
    HRESULT STDMETHODCALLTYPE DeleteStateBlock(DWORD token) override;
    HRESULT STDMETHODCALLTYPE CreateStateBlock(D3DSTATEBLOCKTYPE type, DWORD *token) override;
    HRESULT STDMETHODCALLTYPE SetClipStatus(const D3DCLIPSTATUS8 *st) override;
    HRESULT STDMETHODCALLTYPE GetClipStatus(D3DCLIPSTATUS8 *st) override;
    HRESULT STDMETHODCALLTYPE GetTexture(DWORD stage, IDirect3DBaseTexture8 **out) override;
    HRESULT STDMETHODCALLTYPE SetTexture(DWORD stage, IDirect3DBaseTexture8 *tex) override;
    HRESULT STDMETHODCALLTYPE GetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE t,
                                                   DWORD *val) override;
    HRESULT STDMETHODCALLTYPE SetTextureStageState(DWORD stage, D3DTEXTURESTAGESTATETYPE t,
                                                   DWORD val) override;
    HRESULT STDMETHODCALLTYPE ValidateDevice(DWORD *passes) override;
    HRESULT STDMETHODCALLTYPE GetInfo(DWORD id, void *out, DWORD size) override;
    HRESULT STDMETHODCALLTYPE SetPaletteEntries(UINT idx, const PALETTEENTRY *ent) override;
    HRESULT STDMETHODCALLTYPE GetPaletteEntries(UINT idx, PALETTEENTRY *ent) override;
    HRESULT STDMETHODCALLTYPE SetCurrentTexturePalette(UINT idx) override;
    HRESULT STDMETHODCALLTYPE GetCurrentTexturePalette(UINT *idx) override;
    HRESULT STDMETHODCALLTYPE DrawPrimitive(D3DPRIMITIVETYPE pt, UINT start, UINT cnt) override;
    HRESULT STDMETHODCALLTYPE DrawIndexedPrimitive(D3DPRIMITIVETYPE pt, UINT min_v, UINT num_v,
                                                   UINT start_i, UINT prim_cnt) override;
    HRESULT STDMETHODCALLTYPE DrawPrimitiveUP(D3DPRIMITIVETYPE pt, UINT cnt, const void *data,
                                              UINT stride) override;
    HRESULT STDMETHODCALLTYPE DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE pt, UINT min_v, UINT num_v,
                                                     UINT prim_cnt, const void *idx_data,
                                                     D3DFORMAT idx_fmt, const void *vtx_data,
                                                     UINT stride) override;
    HRESULT STDMETHODCALLTYPE ProcessVertices(UINT src, UINT dst, UINT cnt,
                                              IDirect3DVertexBuffer8 *vb, DWORD flags) override;
    HRESULT STDMETHODCALLTYPE CreateVertexShader(const DWORD *decl, const DWORD *fn, DWORD *out,
                                                 DWORD usage) override;
    HRESULT STDMETHODCALLTYPE SetVertexShader(DWORD h) override;
    HRESULT STDMETHODCALLTYPE GetVertexShader(DWORD *h) override;
    HRESULT STDMETHODCALLTYPE DeleteVertexShader(DWORD h) override;
    HRESULT STDMETHODCALLTYPE SetVertexShaderConstant(DWORD reg, const void *data,
                                                      DWORD cnt) override;
    HRESULT STDMETHODCALLTYPE GetVertexShaderConstant(DWORD reg, void *data, DWORD cnt) override;
    HRESULT STDMETHODCALLTYPE GetVertexShaderDeclaration(DWORD h, void *data, DWORD *sz) override;
    HRESULT STDMETHODCALLTYPE GetVertexShaderFunction(DWORD h, void *data, DWORD *sz) override;
    HRESULT STDMETHODCALLTYPE SetStreamSource(UINT n, IDirect3DVertexBuffer8 *vb,
                                              UINT stride) override;
    HRESULT STDMETHODCALLTYPE GetStreamSource(UINT n, IDirect3DVertexBuffer8 **vb,
                                              UINT *stride) override;
    HRESULT STDMETHODCALLTYPE SetIndices(IDirect3DIndexBuffer8 *ib, UINT base) override;
    HRESULT STDMETHODCALLTYPE GetIndices(IDirect3DIndexBuffer8 **ib, UINT *base) override;
    HRESULT STDMETHODCALLTYPE CreatePixelShader(const DWORD *fn, DWORD *out) override;
    HRESULT STDMETHODCALLTYPE SetPixelShader(DWORD h) override;
    HRESULT STDMETHODCALLTYPE GetPixelShader(DWORD *h) override;
    HRESULT STDMETHODCALLTYPE DeletePixelShader(DWORD h) override;
    HRESULT STDMETHODCALLTYPE SetPixelShaderConstant(DWORD reg, const void *data,
                                                     DWORD cnt) override;
    HRESULT STDMETHODCALLTYPE GetPixelShaderConstant(DWORD reg, void *data, DWORD cnt) override;
    HRESULT STDMETHODCALLTYPE GetPixelShaderFunction(DWORD h, void *data, DWORD *sz) override;
    HRESULT STDMETHODCALLTYPE DrawRectPatch(UINT h, const float *segs,
                                            const D3DRECTPATCH_INFO *info) override;
    HRESULT STDMETHODCALLTYPE DrawTriPatch(UINT h, const float *segs,
                                           const D3DTRIPATCH_INFO *info) override;
    HRESULT STDMETHODCALLTYPE DeletePatch(UINT h) override;

private:
    struct ShaderNode;
    void free_shader_cache() noexcept;
    void release_bound_refs() noexcept;

    IDirect3D8             *d3d_;
    uint32_t                sdk_version_;
    uint32_t                adapter_;
    D3DDEVTYPE              dev_type_;
    HWND                    focus_wnd_;
    DWORD                   behavior_flags_;
    uint32_t                dev_h_;
    uint32_t                sc_h_;
    uint32_t                bb_h_;
    uint32_t                ds_h_;
    uint32_t                cur_rt_h_, cur_rt_mip_, cur_rt_slice_;
    uint32_t                cur_ds_h_;
    bool                    ds_overridden_;
    D3DSURFACE_DESC         cur_rt_desc_, cur_ds_desc_;
    D3DPRESENT_PARAMETERS   pp_;
    WINBOOL                 cursor_visible_;
    ShaderNode             *sh_head_;
    IDirect3DBaseTexture8  *bound_tex_[8];
    IDirect3DVertexBuffer8 *bound_vb_[8];
    UINT                    bound_vb_stride_[8];
    IDirect3DIndexBuffer8  *bound_ib_;
    UINT                    bound_base_vtx_;
    D3DCLIPSTATUS8          clip_status_;
    bool                    recording_sb_;
    DisplayHook             display_;
};

} // namespace d3d8::pe

#endif /* D3D8_PE_DEVICE_HPP */
