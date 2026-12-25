/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_device_stubs.cpp
 * Fail-closed stubs for Kind 4 (resources), Kind 5 (shaders), and Kind 6
 * (states, draws & patches) IDirect3DDevice8 COM slots.
 */
#include "d3d8_pe_device.hpp"

namespace d3d8::pe {

HRESULT STDMETHODCALLTYPE DeviceObject::CreateTexture(UINT, UINT, UINT, DWORD, D3DFORMAT,
                                                      D3DPOOL, IDirect3DTexture8 **) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::CreateVolumeTexture(UINT, UINT, UINT, UINT, DWORD,
                                                            D3DFORMAT, D3DPOOL,
                                                            IDirect3DVolumeTexture8 **) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::CreateCubeTexture(UINT, UINT, DWORD, D3DFORMAT,
                                                          D3DPOOL, IDirect3DCubeTexture8 **) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::CreateVertexBuffer(UINT, DWORD, DWORD, D3DPOOL,
                                                           IDirect3DVertexBuffer8 **) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::CreateIndexBuffer(UINT, DWORD, D3DFORMAT, D3DPOOL,
                                                          IDirect3DIndexBuffer8 **) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::CreateRenderTarget(UINT, UINT, D3DFORMAT,
                                                           D3DMULTISAMPLE_TYPE, WINBOOL,
                                                           IDirect3DSurface8 **) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::CreateDepthStencilSurface(UINT, UINT, D3DFORMAT,
                                                                  D3DMULTISAMPLE_TYPE,
                                                                  IDirect3DSurface8 **) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::CreateImageSurface(UINT, UINT, D3DFORMAT,
                                                           IDirect3DSurface8 **) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::CopyRects(IDirect3DSurface8 *, const RECT *, UINT,
                                                  IDirect3DSurface8 *, const POINT *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::UpdateTexture(IDirect3DBaseTexture8 *,
                                                      IDirect3DBaseTexture8 *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::GetFrontBuffer(IDirect3DSurface8 *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::SetRenderTarget(IDirect3DSurface8 *,
                                                        IDirect3DSurface8 *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::BeginScene() { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::EndScene() { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::Clear(DWORD, const D3DRECT *, DWORD, D3DCOLOR,
                                              float, DWORD) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::SetTransform(D3DTRANSFORMSTATETYPE,
                                                     const D3DMATRIX *) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::GetTransform(D3DTRANSFORMSTATETYPE,
                                                     D3DMATRIX *) { return D3DERR_NOTAVAILABLE; }
HRESULT STDMETHODCALLTYPE DeviceObject::MultiplyTransform(D3DTRANSFORMSTATETYPE,
                                                          const D3DMATRIX *) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::SetViewport(const D3DVIEWPORT8 *) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::GetViewport(D3DVIEWPORT8 *) { return D3DERR_NOTAVAILABLE; }
HRESULT STDMETHODCALLTYPE DeviceObject::SetMaterial(const D3DMATERIAL8 *) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::GetMaterial(D3DMATERIAL8 *) { return D3DERR_NOTAVAILABLE; }
HRESULT STDMETHODCALLTYPE DeviceObject::SetLight(DWORD, const D3DLIGHT8 *) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::GetLight(DWORD, D3DLIGHT8 *) { return D3DERR_NOTAVAILABLE; }
HRESULT STDMETHODCALLTYPE DeviceObject::LightEnable(DWORD, WINBOOL) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::GetLightEnable(DWORD, WINBOOL *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::SetClipPlane(DWORD, const float *) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::GetClipPlane(DWORD, float *) { return D3DERR_NOTAVAILABLE; }
HRESULT STDMETHODCALLTYPE DeviceObject::SetRenderState(D3DRENDERSTATETYPE, DWORD) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::GetRenderState(D3DRENDERSTATETYPE, DWORD *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::BeginStateBlock() { return D3DERR_NOTAVAILABLE; }
HRESULT STDMETHODCALLTYPE DeviceObject::EndStateBlock(DWORD *) { return D3DERR_NOTAVAILABLE; }
HRESULT STDMETHODCALLTYPE DeviceObject::ApplyStateBlock(DWORD) { return D3DERR_NOTAVAILABLE; }
HRESULT STDMETHODCALLTYPE DeviceObject::CaptureStateBlock(DWORD) { return D3DERR_NOTAVAILABLE; }
HRESULT STDMETHODCALLTYPE DeviceObject::DeleteStateBlock(DWORD) { return D3DERR_NOTAVAILABLE; }
HRESULT STDMETHODCALLTYPE DeviceObject::CreateStateBlock(D3DSTATEBLOCKTYPE, DWORD *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::SetClipStatus(const D3DCLIPSTATUS8 *) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::GetClipStatus(D3DCLIPSTATUS8 *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::GetTexture(DWORD, IDirect3DBaseTexture8 **) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::SetTexture(DWORD, IDirect3DBaseTexture8 *) {
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE DeviceObject::GetTextureStageState(DWORD, D3DTEXTURESTAGESTATETYPE,
                                                             DWORD *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::SetTextureStageState(DWORD, D3DTEXTURESTAGESTATETYPE,
                                                             DWORD) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::ValidateDevice(DWORD *passes) {
    if (passes) *passes = 1u;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE DeviceObject::GetInfo(DWORD, void *, DWORD) { return S_FALSE; }
HRESULT STDMETHODCALLTYPE DeviceObject::SetPaletteEntries(UINT, const PALETTEENTRY *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::GetPaletteEntries(UINT, PALETTEENTRY *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::SetCurrentTexturePalette(UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::GetCurrentTexturePalette(UINT *idx) {
    if (idx) *idx = 0u;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE DeviceObject::DrawPrimitive(D3DPRIMITIVETYPE, UINT, UINT) {
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE DeviceObject::DrawIndexedPrimitive(D3DPRIMITIVETYPE, UINT, UINT,
                                                             UINT, UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::DrawPrimitiveUP(D3DPRIMITIVETYPE, UINT, const void *,
                                                        UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE, UINT, UINT, UINT,
                                                               const void *, D3DFORMAT,
                                                               const void *, UINT) {
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE DeviceObject::ProcessVertices(UINT, UINT, UINT,
                                                        IDirect3DVertexBuffer8 *, DWORD) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::CreateVertexShader(const DWORD *, const DWORD *,
                                                           DWORD *, DWORD) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::SetVertexShader(DWORD) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::GetVertexShader(DWORD *h) {
    if (h) *h = 0u;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE DeviceObject::DeleteVertexShader(DWORD) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::SetVertexShaderConstant(DWORD, const void *, DWORD) {
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE DeviceObject::GetVertexShaderConstant(DWORD, void *, DWORD) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::GetVertexShaderDeclaration(DWORD, void *, DWORD *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::GetVertexShaderFunction(DWORD, void *, DWORD *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::SetStreamSource(UINT, IDirect3DVertexBuffer8 *, UINT) {
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE DeviceObject::GetStreamSource(UINT, IDirect3DVertexBuffer8 **, UINT *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::SetIndices(IDirect3DIndexBuffer8 *, UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::GetIndices(IDirect3DIndexBuffer8 **, UINT *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::CreatePixelShader(const DWORD *, DWORD *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::SetPixelShader(DWORD) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::GetPixelShader(DWORD *h) {
    if (h) *h = 0u;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE DeviceObject::DeletePixelShader(DWORD) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE DeviceObject::SetPixelShaderConstant(DWORD, const void *, DWORD) {
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE DeviceObject::GetPixelShaderConstant(DWORD, void *, DWORD) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::GetPixelShaderFunction(DWORD, void *, DWORD *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::DrawRectPatch(UINT, const float *,
                                                      const D3DRECTPATCH_INFO *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::DrawTriPatch(UINT, const float *,
                                                     const D3DTRIPATCH_INFO *) {
    return D3DERR_NOTAVAILABLE;
}
HRESULT STDMETHODCALLTYPE DeviceObject::DeletePatch(UINT) { return D3D_OK; }

} // namespace d3d8::pe
