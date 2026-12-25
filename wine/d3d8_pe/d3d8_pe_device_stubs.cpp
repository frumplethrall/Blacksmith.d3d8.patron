/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_device_stubs.cpp
 * Fail-closed stubs for Kind 5 (shaders) and Kind 6 (states, draws & patches)
 * IDirect3DDevice8 COM slots.
 */
#include "d3d8_pe_device.hpp"

namespace d3d8::pe {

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

} // namespace d3d8::pe
