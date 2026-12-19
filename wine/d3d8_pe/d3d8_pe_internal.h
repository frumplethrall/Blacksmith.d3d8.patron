/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_internal.h
 * Internal pure-C23 declarations for the 32-bit i386 d3d8.dll COM frontend.
 *
 * ZERO static inline functions, ZERO CRT memory/heap imports, ZERO user32.dll imports.
 * Uses only <d3d8.h> (CONST_VTABLE), bs_wine_patron_bridge.h, p_d3d8_types.h, and p_d3d8_rpc_pe.h.
 */
#ifndef D3D8_PE_INTERNAL_H
#define D3D8_PE_INTERNAL_H

#ifndef CONST_VTABLE
#define CONST_VTABLE
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "bs_wine_patron_bridge.h"
#include "p_d3d8_rpc_pe.h"
#include "p_d3d8_types.h"

#include <d3d8.h>
#include <stddef.h>
#include <stdint.h>

#ifndef D3D_SDK_VERSION
#define D3D_SDK_VERSION 220u
#endif
#ifndef D3DPV_DONOTCOPYDATA
#define D3DPV_DONOTCOPYDATA (1u << 0)
#endif

#define D3D8_PE_MAGIC_D3D    0x44334438u /* 'D3D8' */
#define D3D8_PE_MAGIC_DEV    0x44384456u /* 'D8DV' */
#define D3D8_PE_MAGIC_SC     0x44385343u /* 'D8SC' */
#define D3D8_PE_MAGIC_VB     0x44385642u /* 'D8VB' */
#define D3D8_PE_MAGIC_IB     0x44384942u /* 'D8IB' */
#define D3D8_PE_MAGIC_SURF   0x44385346u /* 'D8SF' */
#define D3D8_PE_MAGIC_TEX    0x44385458u /* 'D8TX' */
#define D3D8_PE_MAGIC_CUBE   0x44384342u /* 'D8CB' */
#define D3D8_PE_MAGIC_VOLTEX 0x44385654u /* 'D8VT' */
#define D3D8_PE_MAGIC_VOL    0x4438564Cu /* 'D8VL' */

#define D3D8_PE_MAX_SHADERS  512u

typedef struct d3d8_pe_pdata {
    GUID                  guid;
    void                 *data;
    uint32_t              size;
    uint32_t              is_iunknown;
    struct d3d8_pe_pdata *next;
} d3d8_pe_pdata_t;

typedef struct d3d8_pe_shader_rec {
    uint32_t  guest_h;
    uint32_t  host_h;
    uint32_t *decl;
    uint32_t  decl_dwords;
    uint32_t *func;
    uint32_t  func_dwords;
    uint8_t   is_ps;
    uint8_t   in_use;
    uint16_t  _pad;
} d3d8_pe_shader_rec_t;

typedef struct d3d8_pe_d3d    d3d8_pe_d3d_t;
typedef struct d3d8_pe_dev    d3d8_pe_dev_t;
typedef struct d3d8_pe_sc     d3d8_pe_sc_t;
typedef struct d3d8_pe_vb     d3d8_pe_vb_t;
typedef struct d3d8_pe_ib     d3d8_pe_ib_t;
typedef struct d3d8_pe_surf   d3d8_pe_surf_t;
typedef struct d3d8_pe_tex    d3d8_pe_tex_t;
typedef struct d3d8_pe_cube   d3d8_pe_cube_t;
typedef struct d3d8_pe_voltex d3d8_pe_voltex_t;
typedef struct d3d8_pe_vol    d3d8_pe_vol_t;

struct d3d8_pe_d3d {
    IDirect3D8 iface;
    LONG       refcount;
    uint32_t   magic;
};

struct d3d8_pe_dev {
    IDirect3DDevice8        iface;
    LONG                    refcount;
    uint32_t                magic;
    d3d8_pe_d3d_t          *d3d;
    uint32_t                dev_h;
    uint32_t                adapter;
    D3DDEVTYPE              dev_type;
    HWND                    focus_wnd;
    DWORD                   behavior_flags;
    D3DPRESENT_PARAMETERS   pp;
    d3d8_pe_surf_t         *bb_surf;
    d3d8_pe_surf_t         *auto_ds_surf;
    d3d8_pe_surf_t         *cur_rt;
    d3d8_pe_surf_t         *cur_ds;
    IDirect3DBaseTexture8  *cur_tex[P_D3D8_MAX_STAGES];
    d3d8_pe_vb_t           *cur_vb[P_D3D8_MAX_STREAMS];
    uint32_t                cur_vb_stride[P_D3D8_MAX_STREAMS];
    d3d8_pe_ib_t           *cur_ib;
    uint32_t                cur_base_vtx;
    uint32_t                cur_vs;
    uint32_t                cur_ps;
    WINBOOL                 cursor_visible;
    uint32_t                cursor_x;
    uint32_t                cursor_y;
    d3d8_pe_shader_rec_t   *shaders;
    uint32_t                shader_cap;
};

struct d3d8_pe_sc {
    IDirect3DSwapChain8   iface;
    LONG                  refcount;
    uint32_t              magic;
    d3d8_pe_dev_t        *dev;
    D3DPRESENT_PARAMETERS pp;
    d3d8_pe_surf_t       *bb_surf;
};

struct d3d8_pe_vb {
    IDirect3DVertexBuffer8 iface;
    LONG                   refcount;
    uint32_t               magic;
    d3d8_pe_dev_t         *dev;
    uint32_t               buf_h;
    uint32_t               byte_size;
    DWORD                  usage;
    DWORD                  fvf;
    D3DPOOL                pool;
    DWORD                  priority;
    uint8_t               *shadow;
    uint32_t               lock_off;
    uint32_t               lock_len;
    DWORD                  lock_flags;
    uint8_t                locked;
    uint8_t                host_dirty;
    uint16_t               _pad;
    d3d8_pe_pdata_t       *pdata;
};

struct d3d8_pe_ib {
    IDirect3DIndexBuffer8 iface;
    LONG                  refcount;
    uint32_t              magic;
    d3d8_pe_dev_t        *dev;
    uint32_t              buf_h;
    uint32_t              byte_size;
    DWORD                 usage;
    D3DFORMAT             format;
    D3DPOOL               pool;
    DWORD                 priority;
    uint8_t              *shadow;
    uint32_t              lock_off;
    uint32_t              lock_len;
    DWORD                 lock_flags;
    uint8_t               locked;
    uint8_t               _pad[3];
    d3d8_pe_pdata_t      *pdata;
};

struct d3d8_pe_surf {
    IDirect3DSurface8 iface;
    LONG              refcount;
    uint32_t          magic;
    d3d8_pe_dev_t    *dev;
    IUnknown         *container;  /* non-NULL if mip/face child of texture/cube/swapchain */
    uint32_t          tex_h;
    uint32_t          owns_tex;   /* 1 if standalone surface owning tex_h */
    uint32_t          mip;
    uint32_t          slice;
    uint32_t          width;
    uint32_t          height;
    D3DFORMAT         format;
    DWORD             usage;
    D3DPOOL           pool;
    D3DMULTISAMPLE_TYPE msaa;
    uint8_t          *lock_buf;
    uint32_t          lock_pitch;
    p_d3d8_box_t      lock_box;
    DWORD             lock_flags;
    uint8_t           locked;
    uint8_t           has_lock_box;
    uint16_t          _pad;
    d3d8_pe_pdata_t  *pdata;
};

struct d3d8_pe_tex {
    IDirect3DTexture8 iface;
    LONG              refcount;
    uint32_t          magic;
    d3d8_pe_dev_t    *dev;
    uint32_t          tex_h;
    uint32_t          width;
    uint32_t          height;
    uint32_t          levels;
    DWORD             usage;
    D3DFORMAT         format;
    D3DPOOL           pool;
    DWORD             priority;
    DWORD             lod;
    d3d8_pe_surf_t  **surfs; /* lazy level surfaces [levels] */
    d3d8_pe_pdata_t  *pdata;
};

struct d3d8_pe_cube {
    IDirect3DCubeTexture8 iface;
    LONG                  refcount;
    uint32_t              magic;
    d3d8_pe_dev_t        *dev;
    uint32_t              tex_h;
    uint32_t              edge;
    uint32_t              levels;
    DWORD                 usage;
    D3DFORMAT             format;
    D3DPOOL               pool;
    DWORD                 priority;
    DWORD                 lod;
    d3d8_pe_surf_t      **surfs; /* lazy [6 * levels] */
    d3d8_pe_pdata_t      *pdata;
};

struct d3d8_pe_vol {
    IDirect3DVolume8 iface;
    LONG             refcount;
    uint32_t         magic;
    d3d8_pe_dev_t   *dev;
    IUnknown        *container;
    uint32_t         tex_h;
    uint32_t         mip;
    uint32_t         width;
    uint32_t         height;
    uint32_t         depth;
    D3DFORMAT        format;
    DWORD            usage;
    D3DPOOL          pool;
    uint8_t         *lock_buf;
    uint32_t         lock_row_pitch;
    uint32_t         lock_slice_pitch;
    p_d3d8_box_t     lock_box;
    DWORD            lock_flags;
    uint8_t          locked;
    uint8_t          has_lock_box;
    uint16_t         _pad;
    d3d8_pe_pdata_t *pdata;
};

struct d3d8_pe_voltex {
    IDirect3DVolumeTexture8 iface;
    LONG                    refcount;
    uint32_t                magic;
    d3d8_pe_dev_t          *dev;
    uint32_t                tex_h;
    uint32_t                width;
    uint32_t                height;
    uint32_t                depth;
    uint32_t                levels;
    DWORD                   usage;
    D3DFORMAT               format;
    D3DPOOL                 pool;
    DWORD                   priority;
    DWORD                   lod;
    d3d8_pe_vol_t         **vols; /* lazy [levels] */
    d3d8_pe_pdata_t        *pdata;
};

/* Helpers (d3d8_pe_exports.c) */
int      d3d8_pe_guid_eq(REFIID a, REFIID b);
void     d3d8_pe_copy_str(char *dst, size_t dst_cap, const char *src);
HRESULT  d3d8_pe_hr(int32_t rc);
uint32_t d3d8_pe_mip_count(uint32_t w, uint32_t h, uint32_t d, uint32_t req_levels);
uint32_t d3d8_pe_mip_dim(uint32_t base, uint32_t mip);
int      d3d8_pe_fmt_metrics(D3DFORMAT fmt, uint32_t w, uint32_t h,
                             uint32_t *out_pitch, uint32_t *out_rows, uint32_t *out_bytes);
uint32_t d3d8_pe_count_vs_decl(const DWORD *decl);
uint32_t d3d8_pe_count_sm1_func(const DWORD *func);

HRESULT d3d8_pe_pdata_set(d3d8_pe_pdata_t **head, REFGUID guid, const void *data,
                          DWORD size, DWORD flags);
HRESULT d3d8_pe_pdata_get(const d3d8_pe_pdata_t *head, REFGUID guid, void *data, DWORD *size);
HRESULT d3d8_pe_pdata_free(d3d8_pe_pdata_t **head, REFGUID guid);
void    d3d8_pe_pdata_free_all(d3d8_pe_pdata_t **head);

/* Factories */
IDirect3D8 *d3d8_pe_create_d3d(void);
void        d3d8_pe_fill_caps(D3DCAPS8 *dst, const p_d3d8_caps_t *src,
                              UINT adapter, D3DDEVTYPE dev_type);
void        d3d8_pe_pack_pp(p_d3d8_present_params_t *dst, const D3DPRESENT_PARAMETERS *src,
                            DWORD behavior_flags);

HRESULT d3d8_pe_create_device(d3d8_pe_d3d_t *d3d, UINT adapter, D3DDEVTYPE dev_type,
                              HWND focus_wnd, DWORD behavior_flags,
                              D3DPRESENT_PARAMETERS *pp, IDirect3DDevice8 **out_dev);
HRESULT d3d8_pe_create_swapchain(d3d8_pe_dev_t *dev, D3DPRESENT_PARAMETERS *pp,
                                 IDirect3DSwapChain8 **out_sc);
HRESULT d3d8_pe_create_vb(d3d8_pe_dev_t *dev, UINT len, DWORD usage, DWORD fvf, D3DPOOL pool,
                          IDirect3DVertexBuffer8 **out_vb);
HRESULT d3d8_pe_create_ib(d3d8_pe_dev_t *dev, UINT len, DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                          IDirect3DIndexBuffer8 **out_ib);
HRESULT d3d8_pe_create_surface(d3d8_pe_dev_t *dev, IUnknown *container, uint32_t tex_h,
                               uint32_t owns_tex, uint32_t mip, uint32_t slice,
                               uint32_t w, uint32_t h, D3DFORMAT fmt, DWORD usage,
                               D3DPOOL pool, D3DMULTISAMPLE_TYPE msaa,
                               d3d8_pe_surf_t **out_surf);
HRESULT d3d8_pe_create_tex(d3d8_pe_dev_t *dev, UINT w, UINT h, UINT levels, DWORD usage,
                           D3DFORMAT fmt, D3DPOOL pool, IDirect3DTexture8 **out_tex);
HRESULT d3d8_pe_create_cube(d3d8_pe_dev_t *dev, UINT edge, UINT levels, DWORD usage,
                            D3DFORMAT fmt, D3DPOOL pool, IDirect3DCubeTexture8 **out_cube);
HRESULT d3d8_pe_create_voltex(d3d8_pe_dev_t *dev, UINT w, UINT h, UINT d, UINT levels,
                              DWORD usage, D3DFORMAT fmt, D3DPOOL pool,
                              IDirect3DVolumeTexture8 **out_vt);

uint32_t d3d8_pe_tex_extract_handle(IDirect3DBaseTexture8 *tex);
void     d3d8_pe_tex_extract_meta(IDirect3DBaseTexture8 *tex, uint32_t *out_h,
                                  uint32_t *out_levels, uint32_t *out_slices);

#endif /* D3D8_PE_INTERNAL_H */
