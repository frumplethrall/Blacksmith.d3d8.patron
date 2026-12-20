/*
 * d3d8.patron/tests/win32/test_d3d8_pe_smoke.c
 * 32-bit i386 Win32 Direct3D 8.1 consumer smoke-compile & import-lib link test.
 * Verifies d3d8.dll's exact exports and C COM vtable ABI link cleanly under i686-w64-mingw32.
 */
#ifndef CONST_VTABLE
#define CONST_VTABLE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <d3d8.h>

extern void    WINAPI DebugSetMute(void);
extern HRESULT WINAPI ValidatePixelShader(const DWORD *pPixelShader, const D3DCAPS8 *pCaps,
                                          BOOL bMustBeWithinCaps, char **ppErrorString);
extern HRESULT WINAPI ValidateVertexShader(const DWORD *pVertexShader, const DWORD *pVertexDecl,
                                           const D3DCAPS8 *pCaps, BOOL bMustBeWithinCaps,
                                           char **ppErrorString);

int main(void) {
    DebugSetMute();

    static const DWORD kVs11[] = { 0xFFFE0101u, 0x0000FFFFu };
    static const DWORD kPs11[] = { 0xFFFF0101u, 0x0000FFFFu };
    if (FAILED(ValidateVertexShader(kVs11, NULL, NULL, FALSE, NULL))) return 1;
    if (FAILED(ValidatePixelShader(kPs11, NULL, FALSE, NULL))) return 2;

    IDirect3D8 *d3d = Direct3DCreate8(D3D_SDK_VERSION);
    if (!d3d) return 3;

    D3DCAPS8 caps;
    if (FAILED(IDirect3D8_GetDeviceCaps(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, &caps))) {
        IDirect3D8_Release(d3d);
        return 4;
    }

    D3DPRESENT_PARAMETERS pp = { 0 };
    pp.BackBufferWidth        = 64u;
    pp.BackBufferHeight       = 64u;
    pp.BackBufferFormat       = D3DFMT_A8R8G8B8;
    pp.BackBufferCount        = 1u;
    pp.SwapEffect             = D3DSWAPEFFECT_DISCARD;
    pp.Windowed               = TRUE;
    pp.EnableAutoDepthStencil = TRUE;
    pp.AutoDepthStencilFormat = D3DFMT_D24S8;

    IDirect3DDevice8 *dev = NULL;
    if (FAILED(IDirect3D8_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, NULL,
                                       D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev))) {
        IDirect3D8_Release(d3d);
        return 5;
    }

    (void)IDirect3DDevice8_BeginScene(dev);
    (void)IDirect3DDevice8_Clear(dev, 0u, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,
                                 0xFF0080FFu, 1.0f, 0u);
    (void)IDirect3DDevice8_EndScene(dev);
    (void)IDirect3DDevice8_Present(dev, NULL, NULL, NULL, NULL);

    IDirect3DDevice8_Release(dev);
    IDirect3D8_Release(d3d);
    return 0;
}
