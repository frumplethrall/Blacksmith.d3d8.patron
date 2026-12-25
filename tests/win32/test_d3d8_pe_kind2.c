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

static void test_kind4_com_resources(IDirect3DDevice8 *dev) {
    IDirect3DVertexBuffer8 *vb = NULL;
    IDirect3DIndexBuffer8 *ib = NULL;
    IDirect3DTexture8 *t2d = NULL;
    IDirect3DCubeTexture8 *cube = NULL;
    IDirect3DVolumeTexture8 *vol = NULL;
    IDirect3DVolume8 *vlvl = NULL;
    IDirect3DSurface8 *rt = NULL, *ds = NULL, *img = NULL, *lvl = NULL;
    BYTE *bits = NULL;
    D3DLOCKED_RECT lr;
    D3DLOCKED_BOX lb;
    D3DVERTEXBUFFER_DESC vbd;
    D3DINDEXBUFFER_DESC ibd;
    D3DVOLUME_DESC vold;
    PALETTEENTRY pal[256];
    UINT cur_pal = 0u;
    if (IDirect3DDevice8_CreateVertexBuffer(dev, 64u, 0u, D3DFVF_XYZ, D3DPOOL_MANAGED, &vb) == D3D_OK && vb) {
        if (IDirect3DVertexBuffer8_Lock(vb, 0u, 64u, &bits, 0u) == D3D_OK) IDirect3DVertexBuffer8_Unlock(vb);
        (void)IDirect3DVertexBuffer8_GetDesc(vb, &vbd);
        IDirect3DVertexBuffer8_Release(vb);
    }
    if (IDirect3DDevice8_CreateIndexBuffer(dev, 32u, 0u, D3DFMT_INDEX16, D3DPOOL_MANAGED, &ib) == D3D_OK && ib) {
        if (IDirect3DIndexBuffer8_Lock(ib, 0u, 32u, &bits, 0u) == D3D_OK) IDirect3DIndexBuffer8_Unlock(ib);
        (void)IDirect3DIndexBuffer8_GetDesc(ib, &ibd);
        IDirect3DIndexBuffer8_Release(ib);
    }
    if (IDirect3DDevice8_CreateTexture(dev, 16u, 16u, 0u, 0u, D3DFMT_A8R8G8B8,
                                       D3DPOOL_MANAGED, &t2d) == D3D_OK && t2d) {
        if (IDirect3DTexture8_LockRect(t2d, 0u, &lr, NULL, 0u) == D3D_OK) {
            IDirect3DTexture8_UnlockRect(t2d, 0u);
        }
        if (IDirect3DTexture8_GetSurfaceLevel(t2d, 0u, &lvl) == D3D_OK && lvl) {
            IDirect3DSurface8_Release(lvl);
        }
        IDirect3DTexture8_Release(t2d);
    }
    if (IDirect3DDevice8_CreateCubeTexture(dev, 8u, 1u, 0u, D3DFMT_A8R8G8B8,
                                           D3DPOOL_MANAGED, &cube) == D3D_OK && cube) {
        if (IDirect3DCubeTexture8_LockRect(cube, D3DCUBEMAP_FACE_POSITIVE_X, 0u,
                                           &lr, NULL, 0u) == D3D_OK) {
            IDirect3DCubeTexture8_UnlockRect(cube, D3DCUBEMAP_FACE_POSITIVE_X, 0u);
        }
        IDirect3DCubeTexture8_Release(cube);
    }
    if (IDirect3DDevice8_CreateVolumeTexture(dev, 8u, 8u, 4u, 1u, 0u, D3DFMT_A8R8G8B8,
                                             D3DPOOL_MANAGED, &vol) == D3D_OK && vol) {
        if (IDirect3DVolumeTexture8_LockBox(vol, 0u, &lb, NULL, 0u) == D3D_OK) {
            IDirect3DVolumeTexture8_UnlockBox(vol, 0u);
        }
        if (IDirect3DVolumeTexture8_GetVolumeLevel(vol, 0u, &vlvl) == D3D_OK && vlvl) {
            (void)IDirect3DVolume8_GetDesc(vlvl, &vold);
            IDirect3DVolume8_Release(vlvl);
        }
        IDirect3DVolumeTexture8_Release(vol);
    }
    (void)IDirect3DDevice8_CreateRenderTarget(dev, 16u, 16u, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, FALSE, &rt);
    (void)IDirect3DDevice8_CreateDepthStencilSurface(dev, 16u, 16u, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, &ds);
    (void)IDirect3DDevice8_CreateImageSurface(dev, 16u, 16u, D3DFMT_A8R8G8B8, &img);
    if (rt && img) (void)IDirect3DDevice8_CopyRects(dev, img, NULL, 0u, rt, NULL);
    if (img) (void)IDirect3DDevice8_GetFrontBuffer(dev, img);
    (void)IDirect3DDevice8_SetRenderTarget(dev, rt, ds);
    if (rt) IDirect3DSurface8_Release(rt);
    if (ds) IDirect3DSurface8_Release(ds);
    if (img) IDirect3DSurface8_Release(img);
    ZeroMemory(pal, sizeof(pal));
    (void)IDirect3DDevice8_SetPaletteEntries(dev, 0u, pal);
    (void)IDirect3DDevice8_GetPaletteEntries(dev, 0u, pal);
    (void)IDirect3DDevice8_SetCurrentTexturePalette(dev, 0u);
    (void)IDirect3DDevice8_GetCurrentTexturePalette(dev, &cur_pal);
}

static void test_kind5_com_shaders(IDirect3DDevice8 *dev) {
    static const DWORD kDecl[] = {0x20000000u, 0x40020000u, 0xFFFFFFFFu};
    static const DWORD kVs[] = {0xFFFE0101u, 0x00000001u, 0xC00F0000u, 0x90E40000u, 0x0000FFFFu};
    static const DWORD kPs[] = {0xFFFF0101u, 0x00000001u, 0x800F0000u, 0x90E40000u, 0x0000FFFFu};
    DWORD vsh = 0u, psh = 0u, cur = 0u, sz = 0u;
    float cin[4] = {1.0f, 2.0f, 3.0f, 4.0f};
    float cout[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    DWORD blob[8];
    if (IDirect3DDevice8_CreateVertexShader(dev, kDecl, kVs, &vsh, 0u) == D3D_OK && vsh) {
        (void)IDirect3DDevice8_SetVertexShader(dev, vsh);
        (void)IDirect3DDevice8_GetVertexShader(dev, &cur);
        (void)IDirect3DDevice8_SetVertexShaderConstant(dev, 0u, cin, 1u);
        (void)IDirect3DDevice8_GetVertexShaderConstant(dev, 0u, cout, 1u);
        sz = (DWORD)sizeof(blob);
        (void)IDirect3DDevice8_GetVertexShaderDeclaration(dev, vsh, blob, &sz);
        sz = (DWORD)sizeof(blob);
        (void)IDirect3DDevice8_GetVertexShaderFunction(dev, vsh, blob, &sz);
        (void)IDirect3DDevice8_DeleteVertexShader(dev, vsh);
    }
    if (IDirect3DDevice8_CreatePixelShader(dev, kPs, &psh) == D3D_OK && psh) {
        (void)IDirect3DDevice8_SetPixelShader(dev, psh);
        (void)IDirect3DDevice8_GetPixelShader(dev, &cur);
        (void)IDirect3DDevice8_SetPixelShaderConstant(dev, 0u, cin, 1u);
        (void)IDirect3DDevice8_GetPixelShaderConstant(dev, 0u, cout, 1u);
        sz = (DWORD)sizeof(blob);
        (void)IDirect3DDevice8_GetPixelShaderFunction(dev, psh, blob, &sz);
        (void)IDirect3DDevice8_DeletePixelShader(dev, psh);
    }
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
        test_kind4_com_resources(dev);
        test_kind5_com_shaders(dev);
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
