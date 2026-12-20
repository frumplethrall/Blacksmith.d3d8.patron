/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_exports.c
 * Official Direct3D 8.1 DLL entry exports, COM IID instantiation, format metrics,
 * shader token length calculators, and PrivateData helpers (zero CRT relocs).
 */
#define INITGUID
#ifndef CONST_VTABLE
#define CONST_VTABLE
#endif

#include <initguid.h>
#include "d3d8_pe_internal.h"

/* ---- GUID, String & Status Helpers ---- */

int d3d8_pe_guid_eq(REFIID a, REFIID b) {
    if (!a || !b) return 0;
    if (a->Data1 != b->Data1 || a->Data2 != b->Data2 || a->Data3 != b->Data3) return 0;
    for (uint32_t i = 0u; i < 8u; i++) {
        if (a->Data4[i] != b->Data4[i]) return 0;
    }
    return 1;
}

void d3d8_pe_copy_str(char *dst, size_t dst_cap, const char *src) {
    if (!dst || dst_cap == 0u) return;
    size_t i = 0u;
    if (src) {
        while (i + 1u < dst_cap && src[i] != '\0') {
            dst[i] = src[i];
            i++;
        }
    }
    dst[i] = '\0';
}

HRESULT d3d8_pe_hr(int32_t rc) {
    if (rc == P_D3D8_OK)           return D3D_OK;
    if (rc == P_D3D8_ERR_NOMEM)    return E_OUTOFMEMORY;
    if (rc == P_D3D8_ERR_NOTAVAIL) return D3DERR_NOTAVAILABLE;
    if (rc == P_D3D8_ERR_UNSUPP)   return D3DERR_NOTAVAILABLE;
    if (rc == P_D3D8_ERR_DEVLOST)  return D3DERR_DEVICELOST;
    return D3DERR_INVALIDCALL;
}

uint32_t d3d8_pe_mip_count(uint32_t w, uint32_t h, uint32_t d, uint32_t req_levels) {
    uint32_t max_d = w;
    if (h > max_d) max_d = h;
    if (d > max_d) max_d = d;
    if (max_d == 0u) return 1u;
    uint32_t full = 1u;
    while (max_d > 1u) {
        max_d >>= 1u;
        full++;
    }
    if (req_levels == 0u || req_levels > full) return full;
    return req_levels;
}

uint32_t d3d8_pe_mip_dim(uint32_t base, uint32_t mip) {
    uint32_t v = (mip < 31u) ? (base >> mip) : 1u;
    return (v == 0u) ? 1u : v;
}

/* ---- Format Pitch / Row Metrics (All 37 D3D8 Formats) ---- */

typedef struct d3d8_pe_fmt_rec {
    uint32_t fmt;
    uint8_t  bpb;
    uint8_t  block_dim;
    uint8_t  texel_group;
    uint8_t  _pad;
} d3d8_pe_fmt_rec_t;

static const d3d8_pe_fmt_rec_t kPeFmtTable[] = {
    { P_D3D8_FMT_R8G8B8,       3u, 1u, 1u, 0u },
    { P_D3D8_FMT_A8R8G8B8,     4u, 1u, 1u, 0u },
    { P_D3D8_FMT_X8R8G8B8,     4u, 1u, 1u, 0u },
    { P_D3D8_FMT_R5G6B5,       2u, 1u, 1u, 0u },
    { P_D3D8_FMT_X1R5G5B5,     2u, 1u, 1u, 0u },
    { P_D3D8_FMT_A1R5G5B5,     2u, 1u, 1u, 0u },
    { P_D3D8_FMT_A4R4G4B4,     2u, 1u, 1u, 0u },
    { P_D3D8_FMT_R3G3B2,       1u, 1u, 1u, 0u },
    { P_D3D8_FMT_A8,           1u, 1u, 1u, 0u },
    { P_D3D8_FMT_A8R3G3B2,     2u, 1u, 1u, 0u },
    { P_D3D8_FMT_X4R4G4B4,     2u, 1u, 1u, 0u },
    { P_D3D8_FMT_A2B10G10R10,  4u, 1u, 1u, 0u },
    { P_D3D8_FMT_G16R16,       4u, 1u, 1u, 0u },
    { P_D3D8_FMT_A8P8,         2u, 1u, 1u, 0u },
    { P_D3D8_FMT_P8,           1u, 1u, 1u, 0u },
    { P_D3D8_FMT_L8,           1u, 1u, 1u, 0u },
    { P_D3D8_FMT_A8L8,         2u, 1u, 1u, 0u },
    { P_D3D8_FMT_A4L4,         1u, 1u, 1u, 0u },
    { P_D3D8_FMT_V8U8,         2u, 1u, 1u, 0u },
    { P_D3D8_FMT_L6V5U5,       2u, 1u, 1u, 0u },
    { P_D3D8_FMT_X8L8V8U8,     4u, 1u, 1u, 0u },
    { P_D3D8_FMT_Q8W8V8U8,     4u, 1u, 1u, 0u },
    { P_D3D8_FMT_V16U16,       4u, 1u, 1u, 0u },
    { P_D3D8_FMT_D16_LOCKABLE, 2u, 1u, 1u, 0u },
    { P_D3D8_FMT_D32,          4u, 1u, 1u, 0u },
    { P_D3D8_FMT_D15S1,        2u, 1u, 1u, 0u },
    { P_D3D8_FMT_D24S8,        4u, 1u, 1u, 0u },
    { P_D3D8_FMT_D24X8,        4u, 1u, 1u, 0u },
    { P_D3D8_FMT_D24X4S4,      4u, 1u, 1u, 0u },
    { P_D3D8_FMT_D16,          2u, 1u, 1u, 0u },
    { P_D3D8_FMT_DXT1,         8u, 4u, 1u, 0u },
    { P_D3D8_FMT_DXT2,        16u, 4u, 1u, 0u },
    { P_D3D8_FMT_DXT3,        16u, 4u, 1u, 0u },
    { P_D3D8_FMT_DXT4,        16u, 4u, 1u, 0u },
    { P_D3D8_FMT_DXT5,        16u, 4u, 1u, 0u },
    { P_D3D8_FMT_UYVY,         4u, 1u, 2u, 0u },
    { P_D3D8_FMT_YUY2,         4u, 1u, 2u, 0u },
};

int d3d8_pe_fmt_metrics(D3DFORMAT fmt, uint32_t w, uint32_t h,
                        uint32_t *out_pitch, uint32_t *out_rows, uint32_t *out_bytes) {
    const d3d8_pe_fmt_rec_t *rec = NULL;
    for (size_t i = 0u; i < sizeof(kPeFmtTable) / sizeof(kPeFmtTable[0]); i++) {
        if (kPeFmtTable[i].fmt == (uint32_t)fmt) {
            rec = &kPeFmtTable[i];
            break;
        }
    }
    if (!rec) return 0;
    uint32_t pitch = 0u, rows = 0u;
    if (rec->block_dim > 1u) {
        uint32_t bw = (w + rec->block_dim - 1u) / rec->block_dim;
        uint32_t bh = (h + rec->block_dim - 1u) / rec->block_dim;
        if (bw == 0u) bw = 1u;
        if (bh == 0u) bh = 1u;
        pitch = bw * rec->bpb;
        rows  = bh;
    } else if (rec->texel_group > 1u) {
        uint32_t g = (w + rec->texel_group - 1u) / rec->texel_group;
        if (g == 0u) g = 1u;
        pitch = g * rec->bpb;
        rows  = (h == 0u) ? 1u : h;
    } else {
        pitch = ((w == 0u) ? 1u : w) * rec->bpb;
        rows  = (h == 0u) ? 1u : h;
    }
    if (out_pitch) *out_pitch = pitch;
    if (out_rows)  *out_rows  = rows;
    if (out_bytes) *out_bytes = pitch * rows;
    return 1;
}

/* ---- D3D8 Shader Token Length Calculators ---- */

uint32_t d3d8_pe_count_vs_decl(const DWORD *decl) {
    if (!decl) return 0u;
    for (uint32_t i = 0u; i < 4096u; i++) {
        uint32_t t = (uint32_t)decl[i];
        if (t == 0xFFFFFFFFu) return i + 1u;
        uint32_t ttype = (t >> 29u) & 7u;
        if (ttype == 4u) { /* CONSTMEM */
            uint32_t cnt = (t >> 25u) & 0xFu;
            i += 4u * cnt;
        } else if (ttype == 5u) { /* EXT */
            uint32_t cnt = (t >> 24u) & 0x1Fu;
            i += cnt;
        }
    }
    return 0u;
}

uint32_t d3d8_pe_count_sm1_func(const DWORD *func) {
    if (!func) return 0u;
    for (uint32_t i = 1u; i < 4096u; i++) {
        uint32_t t = (uint32_t)func[i];
        if (t == 0x0000FFFFu) return i + 1u;
        uint32_t op = t & 0xFFFFu;
        if (op == 0xFFFEu) { /* COMMENT */
            i += (t >> 16u) & 0x7FFFu;
        } else if (op == 81u) { /* DEF: 1 dest + 4 literal floats */
            i += 5u;
        }
    }
    return 0u;
}

/* ---- PrivateData Linked-List Helpers ---- */

HRESULT d3d8_pe_pdata_set(d3d8_pe_pdata_t **head, REFGUID guid, const void *data,
                          DWORD size, DWORD flags) {
    if (!head || !guid || (!data && size > 0u)) return D3DERR_INVALIDCALL;
    if ((flags & D3DSPD_IUNKNOWN) != 0u && size != (DWORD)sizeof(IUnknown *)) {
        return D3DERR_INVALIDCALL;
    }
    (void)d3d8_pe_pdata_free(head, guid);

    d3d8_pe_pdata_t *n = (d3d8_pe_pdata_t *)bs_wine_patron_calloc(1u, sizeof(*n));
    if (!n) return E_OUTOFMEMORY;
    n->guid = *guid;
    n->size = (uint32_t)size;
    if ((flags & D3DSPD_IUNKNOWN) != 0u) {
        n->is_iunknown = 1u;
        IUnknown *unk = (IUnknown *)(uintptr_t)data;
        if (unk) unk->lpVtbl->AddRef(unk);
        n->data = unk;
    } else if (size > 0u) {
        n->data = bs_wine_patron_calloc(1u, (size_t)size);
        if (!n->data) {
            bs_wine_patron_free(n);
            return E_OUTOFMEMORY;
        }
        bs_wine_patron_copy(n->data, data, (size_t)size);
    }
    n->next = *head;
    *head   = n;
    return D3D_OK;
}

HRESULT d3d8_pe_pdata_get(const d3d8_pe_pdata_t *head, REFGUID guid, void *data, DWORD *size) {
    if (!guid || !size) return D3DERR_INVALIDCALL;
    for (const d3d8_pe_pdata_t *n = head; n; n = n->next) {
        if (!d3d8_pe_guid_eq(&n->guid, guid)) continue;
        if (!data || *size < n->size) {
            *size = n->size;
            return D3DERR_MOREDATA;
        }
        *size = n->size;
        if (n->is_iunknown) {
            IUnknown *unk = (IUnknown *)n->data;
            if (unk) unk->lpVtbl->AddRef(unk);
            bs_wine_patron_copy(data, &unk, sizeof(unk));
        } else if (n->size > 0u && n->data) {
            bs_wine_patron_copy(data, n->data, (size_t)n->size);
        }
        return D3D_OK;
    }
    return D3DERR_NOTFOUND;
}

HRESULT d3d8_pe_pdata_free(d3d8_pe_pdata_t **head, REFGUID guid) {
    if (!head || !guid) return D3DERR_INVALIDCALL;
    d3d8_pe_pdata_t **pp = head;
    while (*pp) {
        d3d8_pe_pdata_t *n = *pp;
        if (d3d8_pe_guid_eq(&n->guid, guid)) {
            *pp = n->next;
            if (n->is_iunknown) {
                IUnknown *unk = (IUnknown *)n->data;
                if (unk) unk->lpVtbl->Release(unk);
            } else {
                bs_wine_patron_free(n->data);
            }
            bs_wine_patron_free(n);
            return D3D_OK;
        }
        pp = &n->next;
    }
    return D3DERR_NOTFOUND;
}

void d3d8_pe_pdata_free_all(d3d8_pe_pdata_t **head) {
    if (!head) return;
    while (*head) {
        d3d8_pe_pdata_t *n = *head;
        *head = n->next;
        if (n->is_iunknown) {
            IUnknown *unk = (IUnknown *)n->data;
            if (unk) unk->lpVtbl->Release(unk);
        } else {
            bs_wine_patron_free(n->data);
        }
        bs_wine_patron_free(n);
    }
}

/* ---- Official Direct3D 8.1 DLL Exports ---- */

static char *alloc_err_str(const char *msg) {
    size_t n = 0u;
    while (msg && msg[n]) n++;
    char *out = (char *)bs_wine_patron_calloc(1u, n + 1u);
    if (out && n > 0u) bs_wine_patron_copy(out, msg, n);
    return out;
}

void WINAPI DebugSetMute(void) {
}

HRESULT WINAPI ValidatePixelShader(const DWORD *pPixelShader, const D3DCAPS8 *pCaps,
                                   BOOL bMustBeWithinCaps, char **ppErrorString) {
    if (ppErrorString) *ppErrorString = NULL;
    if (!pPixelShader) return E_FAIL;

    uint32_t tok = (uint32_t)pPixelShader[0];
    uint32_t tag = tok & 0xFFFF0000u;
    uint32_t maj = (tok >> 8u) & 0xFFu;
    uint32_t min = tok & 0xFFu;
    if (tag != 0xFFFF0000u || maj != 1u || min > 4u) {
        if (ppErrorString) *ppErrorString = alloc_err_str("Unsupported pixel shader version");
        return E_FAIL;
    }
    if (bMustBeWithinCaps && pCaps && tok > (uint32_t)pCaps->PixelShaderVersion) {
        if (ppErrorString) *ppErrorString = alloc_err_str("Pixel shader exceeds device caps");
        return E_FAIL;
    }
    if (d3d8_pe_count_sm1_func(pPixelShader) == 0u) {
        if (ppErrorString) *ppErrorString = alloc_err_str("Unterminated pixel shader");
        return E_FAIL;
    }
    return S_OK;
}

HRESULT WINAPI ValidateVertexShader(const DWORD *pVertexShader, const DWORD *pVertexDecl,
                                    const D3DCAPS8 *pCaps, BOOL bMustBeWithinCaps,
                                    char **ppErrorString) {
    if (ppErrorString) *ppErrorString = NULL;
    if (!pVertexShader) return E_FAIL;
    if (pVertexDecl && d3d8_pe_count_vs_decl(pVertexDecl) == 0u) {
        if (ppErrorString) *ppErrorString = alloc_err_str("Unterminated vertex declaration");
        return E_FAIL;
    }

    uint32_t tok = (uint32_t)pVertexShader[0];
    uint32_t tag = tok & 0xFFFF0000u;
    uint32_t maj = (tok >> 8u) & 0xFFu;
    uint32_t min = tok & 0xFFu;
    if (tag != 0xFFFE0000u || maj != 1u || min > 1u) {
        if (ppErrorString) *ppErrorString = alloc_err_str("Unsupported vertex shader version");
        return E_FAIL;
    }
    if (bMustBeWithinCaps && pCaps && tok > (uint32_t)pCaps->VertexShaderVersion) {
        if (ppErrorString) *ppErrorString = alloc_err_str("Vertex shader exceeds device caps");
        return E_FAIL;
    }
    if (d3d8_pe_count_sm1_func(pVertexShader) == 0u) {
        if (ppErrorString) *ppErrorString = alloc_err_str("Unterminated vertex shader");
        return E_FAIL;
    }
    return S_OK;
}

IDirect3D8 *WINAPI Direct3DCreate8(UINT SDKVersion) {
    /* Accept DirectX 8.0 (120) and DirectX 8.1 (220 / D3D_SDK_VERSION). */
    if (SDKVersion != 120u && SDKVersion != (UINT)D3D_SDK_VERSION) {
        return NULL;
    }
    return d3d8_pe_create_d3d();
}
