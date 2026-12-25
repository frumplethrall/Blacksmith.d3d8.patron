/*
 * d3d8.patron/tests/win32/test_d3d8_pe_kind2.c
 * 32-bit i386 Win32 PE smoke binary linked directly against libd3d8.dll.a.
 */
#define COBJMACROS
#define INITGUID
#include <initguid.h>
#include <d3d8.h>

#include <stdint.h>

extern HRESULT WINAPI ValidatePixelShader(const DWORD *ps, const D3DCAPS8 *caps,
                                          BOOL within_caps, char **err);
extern HRESULT WINAPI ValidateVertexShader(const DWORD *vs, const DWORD *decl,
                                           const D3DCAPS8 *caps, BOOL within_caps, char **err);
extern void WINAPI DebugSetMute(void);

static int test_shader_validators(void) {
    static const DWORD kVs11[] = {0xFFFE0101u, 0x0000FFFFu};
    static const DWORD kPs14[] = {0xFFFF0104u, 0x0000FFFFu};
    static const DWORD kBadPs[] = {0xFFFF0200u, 0x0000FFFFu};
    static const DWORD kDecl[] = {0xFFFFFFFFu};
    char *err = NULL;
    if (ValidateVertexShader(kVs11, kDecl, NULL, FALSE, &err) != S_OK) return 1;
    if (ValidatePixelShader(kPs14, NULL, FALSE, &err) != S_OK) return 2;
    if (ValidatePixelShader(kBadPs, NULL, FALSE, &err) == S_OK) return 3;
    if (err) HeapFree(GetProcessHeap(), 0u, err);
    return 0;
}

static int test_kind3_com_surfaces(IDirect3D8 *d81) {
    D3DCAPS8 caps;
    D3DDISPLAYMODE mode;
    D3DPRESENT_PARAMETERS pp;
    IDirect3DDevice8 *dev = NULL;
    IDirect3DSwapChain8 *sc = NULL;
    IDirect3DSurface8 *bb = NULL;
    D3DSURFACE_DESC desc;
    D3DGAMMARAMP ramp;
    (void)IDirect3D8_GetDeviceCaps(d81, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, &caps);
    (void)IDirect3D8_GetAdapterDisplayMode(d81, D3DADAPTER_DEFAULT, &mode);
    (void)IDirect3D8_CheckDeviceFormat(d81, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL,
                                       D3DFMT_X8R8G8B8, 0u, D3DRTYPE_TEXTURE, D3DFMT_DXT1);
    ZeroMemory(&pp, sizeof(pp));
    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_UNKNOWN;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;
    if (IDirect3D8_CreateDevice(d81, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, NULL,
                                D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev) == D3D_OK && dev) {
        (void)IDirect3DDevice8_TestCooperativeLevel(dev);
        (void)IDirect3DDevice8_Present(dev, NULL, NULL, NULL, NULL);
        if (IDirect3DDevice8_GetBackBuffer(dev, 0u, D3DBACKBUFFER_TYPE_MONO, &bb) == D3D_OK && bb) {
            (void)IDirect3DSurface8_GetDesc(bb, &desc);
            IDirect3DSurface8_Release(bb);
        }
        if (IDirect3DDevice8_CreateAdditionalSwapChain(dev, &pp, &sc) == D3D_OK && sc) {
            (void)IDirect3DSwapChain8_Present(sc, NULL, NULL, NULL, NULL);
            IDirect3DSwapChain8_Release(sc);
        }
        IDirect3DDevice8_GetGammaRamp(dev, &ramp);
        IDirect3DDevice8_SetGammaRamp(dev, 0u, &ramp);
        (void)IDirect3DDevice8_Reset(dev, &pp);
        IDirect3DDevice8_Release(dev);
    }
    return 0;
}

int main(void) {
    DebugSetMute();
    if (Direct3DCreate8(999u) != NULL) return 10;

    IDirect3D8 *d80 = Direct3DCreate8(120u);
    if (!d80) return 11;
    if (IDirect3D8_GetAdapterCount(d80) < 1u) return 12;
    if (IDirect3D8_Release(d80) != 0u) return 13;

    IDirect3D8 *d81 = Direct3DCreate8(D3D_SDK_VERSION);
    if (!d81) return 14;
    void *qi = NULL;
    if (IDirect3D8_QueryInterface(d81, &IID_IDirect3D8, &qi) != S_OK || !qi) return 15;
    if (IDirect3D8_Release((IDirect3D8 *)qi) != 1u) return 16;
    if (test_kind3_com_surfaces(d81) != 0) return 17;
    if (IDirect3D8_Release(d81) != 0u) return 18;

    return test_shader_validators();
}
