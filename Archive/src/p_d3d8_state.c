/*
 * d3d8.patron/src/p_d3d8_state.c
 * Pure-C23 Direct3D 8.1 Render State Machine, FVF Decoder, Matrix Math,
 * State Blocks, and Fixed-Function / Programmable Uniform Packer.
 *
 * ZERO mutable globals, ZERO raw libc heap/mem/OS primitives, ZERO C++.
 */
#include "p_d3d8_internal.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

/* D3DRENDERSTATETYPE numeric values (exact DX 8.1 SDK ABI) */
enum {
    RS_ZENABLE                 = 7u,   RS_FILLMODE                = 8u,
    RS_SHADEMODE               = 9u,   RS_LINEPATTERN             = 10u,
    RS_ZWRITEENABLE            = 14u,  RS_ALPHATESTENABLE         = 15u,
    RS_LASTPIXEL               = 16u,  RS_SRCBLEND                = 19u,
    RS_DESTBLEND               = 20u,  RS_CULLMODE                = 22u,
    RS_ZFUNC                   = 23u,  RS_ALPHAREF                = 24u,
    RS_ALPHAFUNC               = 25u,  RS_DITHERENABLE            = 26u,
    RS_ALPHABLENDENABLE        = 27u,  RS_FOGENABLE               = 28u,
    RS_SPECULARENABLE          = 29u,  RS_FOGCOLOR                = 34u,
    RS_FOGTABLEMODE            = 35u,  RS_FOGSTART                = 36u,
    RS_FOGEND                  = 37u,  RS_FOGDENSITY              = 38u,
    RS_EDGEANTIALIAS           = 40u,  RS_ZBIAS                   = 47u,
    RS_RANGEFOGENABLE          = 48u,  RS_STENCILENABLE           = 52u,
    RS_STENCILFAIL             = 53u,  RS_STENCILZFAIL            = 54u,
    RS_STENCILPASS             = 55u,  RS_STENCILFUNC             = 56u,
    RS_STENCILREF              = 57u,  RS_STENCILMASK             = 58u,
    RS_STENCILWRITEMASK        = 59u,  RS_TEXTUREFACTOR           = 60u,
    RS_WRAP0                   = 128u, RS_WRAP7                   = 135u,
    RS_CLIPPING                = 136u, RS_LIGHTING                = 137u,
    RS_AMBIENT                 = 139u, RS_FOGVERTEXMODE           = 140u,
    RS_COLORVERTEX             = 141u, RS_LOCALVIEWER             = 142u,
    RS_NORMALIZENORMALS        = 143u, RS_DIFFUSEMATERIALSOURCE   = 145u,
    RS_SPECULARMATERIALSOURCE  = 146u, RS_AMBIENTMATERIALSOURCE   = 147u,
    RS_EMISSIVEMATERIALSOURCE  = 148u, RS_VERTEXBLEND             = 151u,
    RS_CLIPPLANEENABLE         = 152u, RS_SOFTWAREVERTEXPROC      = 153u,
    RS_POINTSIZE               = 154u, RS_POINTSIZE_MIN           = 155u,
    RS_POINTSPRITEENABLE       = 156u, RS_POINTSCALEENABLE        = 157u,
    RS_POINTSCALE_A            = 158u, RS_POINTSCALE_B            = 159u,
    RS_POINTSCALE_C            = 160u, RS_MULTISAMPLEANTIALIAS    = 161u,
    RS_MULTISAMPLEMASK         = 162u, RS_PATCHEDGESTYLE          = 163u,
    RS_PATCHSEGMENTS           = 164u, RS_POINTSIZE_MAX           = 166u,
    RS_INDEXEDVERTEXBLEND      = 167u, RS_COLORWRITEENABLE        = 168u,
    RS_TWEENFACTOR             = 170u, RS_BLENDOP                 = 171u,
    RS_POSITIONORDER           = 172u, RS_NORMALORDER             = 173u,
};

/* D3DTEXTURESTAGESTATETYPE numeric values */
enum {
    TSS_COLOROP               = 1u,  TSS_COLORARG1             = 2u,
    TSS_COLORARG2             = 3u,  TSS_ALPHAOP               = 4u,
    TSS_ALPHAARG1             = 5u,  TSS_ALPHAARG2             = 6u,
    TSS_BUMPENVMAT00          = 7u,  TSS_BUMPENVMAT01          = 8u,
    TSS_BUMPENVMAT10          = 9u,  TSS_BUMPENVMAT11          = 10u,
    TSS_TEXCOORDINDEX         = 11u, TSS_ADDRESSU              = 13u,
    TSS_ADDRESSV              = 14u, TSS_BORDERCOLOR           = 15u,
    TSS_MAGFILTER             = 16u, TSS_MINFILTER             = 17u,
    TSS_MIPFILTER             = 18u, TSS_MIPMAPLODBIAS         = 19u,
    TSS_MAXMIPLEVEL           = 20u, TSS_MAXANISOTROPY         = 21u,
    TSS_BUMPENVLSCALE         = 22u, TSS_BUMPENVLOFFSET        = 23u,
    TSS_TEXTURETRANSFORMFLAGS = 24u, TSS_ADDRESSW              = 25u,
    TSS_COLORARG0             = 26u, TSS_ALPHAARG0             = 27u,
    TSS_RESULTARG             = 28u,
};

/* D3DFVF bits */
enum {
    FVF_POSITION_MASK   = 0x000Eu,
    FVF_XYZ             = 0x0002u,
    FVF_XYZRHW          = 0x0004u,
    FVF_XYZB1           = 0x0006u,
    FVF_XYZB5           = 0x000Eu,
    FVF_NORMAL          = 0x0010u,
    FVF_PSIZE           = 0x0020u,
    FVF_DIFFUSE         = 0x0040u,
    FVF_SPECULAR        = 0x0080u,
    FVF_TEXCOUNT_MASK   = 0x0F00u,
    FVF_TEXCOUNT_SHIFT  = 8u,
    FVF_LASTBETA_UBYTE4 = 0x1000u,
};

#define D3D8_MAX_TRACKED_LIGHTS 64u
#define D3D8_SB_INIT_CAP        32u

static uint32_t f32_to_u32(float f) {
    union { float f; uint32_t u; } v = { .f = f };
    return v.u;
}

static float u32_to_f32(uint32_t u) {
    union { uint32_t u; float f; } v = { .u = u };
    return v.f;
}

static p_d3d8_f4_t d3d_color_to_f4(uint32_t c) {
    p_d3d8_f4_t r;
    r.v[0] = (float)((c >> 16) & 0xFFu) / 255.0f;
    r.v[1] = (float)((c >> 8) & 0xFFu) / 255.0f;
    r.v[2] = (float)(c & 0xFFu) / 255.0f;
    r.v[3] = (float)((c >> 24) & 0xFFu) / 255.0f;
    return r;
}

static p_d3d8_light_t d3d8_default_light(void) {
    p_d3d8_light_t l;
    (void)bs_mem_zero(nullptr, &l, sizeof(l));
    l.type         = 3u; /* D3DLIGHT_DIRECTIONAL */
    l.diffuse[0]   = 1.0f;
    l.diffuse[1]   = 1.0f;
    l.diffuse[2]   = 1.0f;
    l.direction[2] = 1.0f;
    return l;
}

/* ============================================================================
 * Row-Major Matrix Math (D3DMATRIX: v * M) & FVF Layout Decoder
 * ============================================================================ */
void p_d3d8_mat_identity(p_d3d8_m4_t *out) {
    if (!out) return;
    (void)bs_mem_zero(nullptr, out, sizeof(*out));
    out->m[0] = out->m[5] = out->m[10] = out->m[15] = 1.0f;
}

void p_d3d8_mat_mul(const p_d3d8_m4_t *a, const p_d3d8_m4_t *b, p_d3d8_m4_t *out) {
    p_d3d8_m4_t r;
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            float s = 0.0f;
            for (int k = 0; k < 4; k++) s += a->m[i * 4 + k] * b->m[k * 4 + j];
            r.m[i * 4 + j] = s;
        }
    }
    *out = r;
}

void p_d3d8_mat_normal(const p_d3d8_m4_t *m, p_d3d8_m4_t *out) {
    float a = m->m[0], b = m->m[1], c = m->m[2];
    float d = m->m[4], e = m->m[5], f = m->m[6];
    float g = m->m[8], h = m->m[9], i = m->m[10];
    p_d3d8_m4_t r;
    p_d3d8_mat_identity(&r);
    float A = e * i - f * h, B = -(d * i - f * g), C = d * h - e * g;
    float det = a * A + b * B + c * C;
    if (fabsf(det) < 1e-20f) {
        for (int y = 0; y < 3; y++) {
            for (int x = 0; x < 3; x++) r.m[y * 4 + x] = m->m[y * 4 + x];
        }
        *out = r;
        return;
    }
    float inv = 1.0f / det;
    r.m[0]  = A * inv;                 r.m[1]  = B * inv;                 r.m[2]  = C * inv;
    r.m[4]  = -(b * i - c * h) * inv;  r.m[5]  = (a * i - c * g) * inv;   r.m[6]  = -(a * h - b * g) * inv;
    r.m[8]  = (b * f - c * e) * inv;   r.m[9]  = -(a * f - c * d) * inv;  r.m[10] = (a * e - b * d) * inv;
    *out = r;
}

int p_d3d8_mat_inv(const p_d3d8_m4_t *m, p_d3d8_m4_t *out) {
    const float *a = m->m;
    float s0 = a[0] * a[5] - a[4] * a[1],  s1 = a[0] * a[6] - a[4] * a[2];
    float s2 = a[0] * a[7] - a[4] * a[3],  s3 = a[1] * a[6] - a[5] * a[2];
    float s4 = a[1] * a[7] - a[5] * a[3],  s5 = a[2] * a[7] - a[6] * a[3];
    float c5 = a[10] * a[15] - a[14] * a[11], c4 = a[9] * a[15] - a[13] * a[11];
    float c3 = a[9] * a[14] - a[13] * a[10],  c2 = a[8] * a[15] - a[12] * a[11];
    float c1 = a[8] * a[14] - a[12] * a[10],  c0 = a[8] * a[13] - a[12] * a[9];
    float det = s0 * c5 - s1 * c4 + s2 * c3 + s3 * c2 - s4 * c1 + s5 * c0;
    if (fabsf(det) < 1e-30f) return 0;
    float k = 1.0f / det;
    p_d3d8_m4_t r;
    r.m[0]  = (a[5] * c5 - a[6] * c4 + a[7] * c3) * k;
    r.m[1]  = (-a[1] * c5 + a[2] * c4 - a[3] * c3) * k;
    r.m[2]  = (a[13] * s5 - a[14] * s4 + a[15] * s3) * k;
    r.m[3]  = (-a[9] * s5 + a[10] * s4 - a[11] * s3) * k;
    r.m[4]  = (-a[4] * c5 + a[6] * c2 - a[7] * c1) * k;
    r.m[5]  = (a[0] * c5 - a[2] * c2 + a[3] * c1) * k;
    r.m[6]  = (-a[12] * s5 + a[14] * s2 - a[15] * s1) * k;
    r.m[7]  = (a[8] * s5 - a[10] * s2 + a[11] * s1) * k;
    r.m[8]  = (a[4] * c4 - a[5] * c2 + a[7] * c0) * k;
    r.m[9]  = (-a[0] * c4 + a[1] * c2 - a[3] * c0) * k;
    r.m[10] = (a[12] * s4 - a[13] * s2 + a[15] * s0) * k;
    r.m[11] = (-a[8] * s4 + a[9] * s2 - a[11] * s0) * k;
    r.m[12] = (-a[4] * c3 + a[5] * c1 - a[6] * c0) * k;
    r.m[13] = (a[0] * c3 - a[1] * c1 + a[2] * c0) * k;
    r.m[14] = (-a[12] * s3 + a[13] * s1 - a[14] * s0) * k;
    r.m[15] = (a[8] * s3 - a[9] * s1 + a[10] * s0) * k;
    *out = r;
    return 1;
}

void p_d3d8_mat_xform4(const float v[4], const p_d3d8_m4_t *m, float out[4]) {
    float r0 = v[0] * m->m[0] + v[1] * m->m[4] + v[2] * m->m[8]  + v[3] * m->m[12];
    float r1 = v[0] * m->m[1] + v[1] * m->m[5] + v[2] * m->m[9]  + v[3] * m->m[13];
    float r2 = v[0] * m->m[2] + v[1] * m->m[6] + v[2] * m->m[10] + v[3] * m->m[14];
    float r3 = v[0] * m->m[3] + v[1] * m->m[7] + v[2] * m->m[11] + v[3] * m->m[15];
    out[0] = r0; out[1] = r1; out[2] = r2; out[3] = r3;
}

static const uint8_t kVtxFmtBytes[8] = { 4u, 8u, 12u, 16u, 4u, 4u, 4u, 8u };
static const uint8_t kVtxFmtComps[8] = { 1u, 2u, 3u, 4u, 4u, 4u, 2u, 4u };
static const uint8_t kTcFmtLut[4]    = { 1u, 2u, 3u, 0u }; /* 0->F2, 1->F3, 2->F4, 3->F1 */

static void fvf_add(p_d3d8_vtx_layout_t *l, uint32_t reg, uint8_t fmt, uint32_t *off) {
    l->reg[reg].present = 1u;
    l->reg[reg].stream  = 0u;
    l->reg[reg].fmt     = fmt;
    l->reg[reg].offset  = (uint16_t)(*off);
    *off += kVtxFmtBytes[fmt];
}

int p_d3d8_layout_from_fvf(uint32_t fvf, p_d3d8_vtx_layout_t *out) {
    if (!out) return 0;
    (void)bs_mem_zero(nullptr, out, sizeof(*out));
    uint32_t pos = fvf & FVF_POSITION_MASK;
    uint32_t off = 0u;
    if (pos == FVF_XYZRHW) {
        fvf_add(out, 0u, 3u, &off); /* FLOAT4 */
        out->pretransformed = 1u;
    } else if (pos == FVF_XYZ) {
        fvf_add(out, 0u, 2u, &off); /* FLOAT3 */
    } else if (pos >= FVF_XYZB1 && pos <= FVF_XYZB5) {
        fvf_add(out, 0u, 2u, &off);
        uint32_t betas = (pos - FVF_XYZB1) / 2u + 1u;
        int      last_u4 = (fvf & FVF_LASTBETA_UBYTE4) != 0u;
        uint32_t weights = last_u4 ? (betas - 1u) : betas;
        if (weights > 0u) fvf_add(out, 1u, (uint8_t)((weights > 4u ? 4u : weights) - 1u), &off);
        if (last_u4)      fvf_add(out, 2u, 5u, &off); /* UBYTE4 */
    } else {
        return 0;
    }
    if (fvf & FVF_NORMAL)   fvf_add(out, 3u, 2u, &off); /* FLOAT3 */
    if (fvf & FVF_PSIZE)    fvf_add(out, 4u, 0u, &off); /* FLOAT1 */
    if (fvf & FVF_DIFFUSE)  fvf_add(out, 5u, 4u, &off); /* D3DCOLOR */
    if (fvf & FVF_SPECULAR) fvf_add(out, 6u, 4u, &off); /* D3DCOLOR */
    uint32_t tc = (fvf & FVF_TEXCOUNT_MASK) >> FVF_TEXCOUNT_SHIFT;
    for (uint32_t i = 0u; i < tc && i < P_D3D8_MAX_STAGES; i++) {
        uint8_t fmt = kTcFmtLut[(fvf >> (16u + i * 2u)) & 3u];
        fvf_add(out, 7u + i, fmt, &off);
    }
    out->implied_stride[0] = off;
    out->stream_mask       = 1u;
    out->valid             = 1u;
    return 1;
}

/* ============================================================================
 * Opaque Device State & State Block Storage
 * ============================================================================ */
typedef struct d3d8_light_ent {
    uint32_t       index;
    uint8_t        valid;
    uint8_t        enabled;
    uint16_t       _pad;
    p_d3d8_light_t light;
} d3d8_light_ent_t;

typedef struct d3d8_vals {
    uint32_t          rs[P_D3D8_RS_MAX];
    uint32_t          tss[P_D3D8_MAX_STAGES][P_D3D8_TSS_MAX];
    p_d3d8_m4_t       view;
    p_d3d8_m4_t       projection;
    p_d3d8_m4_t       world[P_D3D8_MAX_WORLD_MATS];
    p_d3d8_m4_t       texture[P_D3D8_MAX_STAGES];
    p_d3d8_material_t material;
    p_d3d8_viewport_t viewport;
    float             clip_planes[P_D3D8_MAX_CLIP_PLANES][4];
    d3d8_light_ent_t  lights[D3D8_MAX_TRACKED_LIGHTS];
    uint32_t          light_cnt;
    uint32_t          tex_handles[P_D3D8_MAX_STAGES];
    uint32_t          stream_vbs[P_D3D8_MAX_STREAMS];
    uint32_t          stream_strides[P_D3D8_MAX_STREAMS];
    uint32_t          ib_handle;
    uint32_t          base_vtx;
    uint32_t          vs_fvf_or_h;
    uint8_t           vs_is_handle;
    uint8_t           _pad[3];
    uint32_t          ps_handle;
    float             vs_consts[P_D3D8_MAX_VS_CONSTS][4];
    float             ps_consts[P_D3D8_MAX_PS_CONSTS][4];
    uint32_t          palette_num;
} d3d8_vals_t;

typedef struct d3d8_mask {
    uint32_t rs[8];
    uint32_t tss[P_D3D8_MAX_STAGES];
    uint32_t world[8];
    uint32_t vs_consts[3];
    uint8_t  tex_xform;
    uint8_t  clip_planes;
    uint8_t  textures;
    uint8_t  streams;
    uint8_t  ps_consts;
    uint8_t  view;
    uint8_t  projection;
    uint8_t  material;
    uint8_t  viewport;
    uint8_t  indices;
    uint8_t  vertex_shader;
    uint8_t  pixel_shader;
    uint8_t  palette;
    uint8_t  all_lights;
    uint8_t  light_enables_only;
    uint8_t  _pad;
    uint64_t light_desc_mask; /* bits matching vals.lights[] indices */
    uint64_t light_en_mask;
} d3d8_mask_t;

typedef struct d3d8_sb {
    d3d8_mask_t mask;
    d3d8_vals_t vals;
} d3d8_sb_t;

struct p_d3d8_state {
    p_d3d8_dev_t       *dev;
    bs_lock_t           lock;
    d3d8_vals_t         cur;
    uint32_t            rt_handle;
    uint32_t            ds_handle;
    p_d3d8_clip_status_t clip_status;
    p_d3d8_gamma_ramp_t gamma_ramp;
    uint8_t             gamma_custom;
    uint8_t             recording;
    uint16_t            _pad;
    d3d8_sb_t          *rec_sb;
    d3d8_sb_t         **sbs;
    uint32_t            sb_cap;
};

static void bit_set(uint32_t *words, uint32_t bit) { words[bit >> 5] |= 1u << (bit & 31u); }
static int  bit_get(const uint32_t *words, uint32_t bit) { return (words[bit >> 5] >> (bit & 31u)) & 1u; }

static d3d8_light_ent_t *light_find(d3d8_vals_t *v, uint32_t index, int create, uint32_t *out_slot) {
    for (uint32_t i = 0u; i < v->light_cnt; i++) {
        if (v->lights[i].valid && v->lights[i].index == index) {
            if (out_slot) *out_slot = i;
            return &v->lights[i];
        }
    }
    if (!create || v->light_cnt >= D3D8_MAX_TRACKED_LIGHTS) return nullptr;
    uint32_t s = v->light_cnt++;
    v->lights[s].index   = index;
    v->lights[s].valid   = 1u;
    v->lights[s].enabled = 0u;
    v->lights[s].light   = d3d8_default_light();
    if (out_slot) *out_slot = s;
    return &v->lights[s];
}

static const d3d8_light_ent_t *light_find_ro(const d3d8_vals_t *v, uint32_t index) {
    for (uint32_t i = 0u; i < v->light_cnt; i++) {
        if (v->lights[i].valid && v->lights[i].index == index) return &v->lights[i];
    }
    return nullptr;
}

/* ============================================================================
 * Immutable State Defaults & State Block Masks (Exact D3D8.1 SDK Spec)
 * ============================================================================ */
static const uint16_t kPixelRS[] = {
    RS_ZENABLE, RS_FILLMODE, RS_SHADEMODE, RS_LINEPATTERN, RS_ZWRITEENABLE, RS_ALPHATESTENABLE,
    RS_LASTPIXEL, RS_SRCBLEND, RS_DESTBLEND, RS_ZFUNC, RS_ALPHAREF, RS_ALPHAFUNC,
    RS_DITHERENABLE, RS_FOGSTART, RS_FOGEND, RS_FOGDENSITY, RS_EDGEANTIALIAS,
    RS_ALPHABLENDENABLE, RS_ZBIAS, RS_STENCILENABLE, RS_STENCILFAIL, RS_STENCILZFAIL,
    RS_STENCILPASS, RS_STENCILFUNC, RS_STENCILREF, RS_STENCILMASK, RS_STENCILWRITEMASK,
    RS_TEXTUREFACTOR, 128u, 129u, 130u, 131u, 132u, 133u, 134u, 135u,
    RS_COLORWRITEENABLE, RS_BLENDOP,
};

static const uint16_t kVertexRS[] = {
    RS_SHADEMODE, RS_SPECULARENABLE, RS_CULLMODE, RS_FOGENABLE, RS_FOGCOLOR, RS_FOGTABLEMODE,
    RS_FOGSTART, RS_FOGEND, RS_FOGDENSITY, RS_FOGVERTEXMODE, RS_RANGEFOGENABLE, RS_AMBIENT,
    RS_COLORVERTEX, RS_LIGHTING, RS_NORMALIZENORMALS, RS_LOCALVIEWER, RS_DIFFUSEMATERIALSOURCE,
    RS_SPECULARMATERIALSOURCE, RS_AMBIENTMATERIALSOURCE, RS_EMISSIVEMATERIALSOURCE, RS_VERTEXBLEND,
    RS_CLIPPING, RS_CLIPPLANEENABLE, RS_SOFTWAREVERTEXPROC, RS_POINTSIZE, RS_POINTSIZE_MIN,
    RS_POINTSPRITEENABLE, RS_POINTSCALEENABLE, RS_POINTSCALE_A, RS_POINTSCALE_B, RS_POINTSCALE_C,
    RS_MULTISAMPLEANTIALIAS, RS_MULTISAMPLEMASK, RS_PATCHEDGESTYLE, RS_PATCHSEGMENTS,
    RS_POINTSIZE_MAX, RS_INDEXEDVERTEXBLEND, RS_TWEENFACTOR, RS_POSITIONORDER, RS_NORMALORDER,
};

static void d3d8_init_gamma_identity(p_d3d8_gamma_ramp_t *g) {
    for (uint32_t i = 0u; i < 256u; i++) {
        uint16_t v  = (uint16_t)(i * 257u);
        g->red[i]   = v;
        g->green[i] = v;
        g->blue[i]  = v;
    }
}

void p_d3d8_state_reset_defaults(p_d3d8_state_t *st, uint32_t bb_h, uint32_t ds_h,
                                 uint32_t w, uint32_t h, int has_ds) {
    if (!st) return;
    bs_mem_t *hm = st->dev->ctx->host_mem;
    bs_lock_lock(&st->lock);
    (void)bs_mem_zero(hm, &st->cur, sizeof(st->cur));
    uint32_t *rs = st->cur.rs;
    rs[RS_ZENABLE]                = has_ds ? 1u : 0u;
    rs[RS_FILLMODE]               = 3u; /* SOLID */
    rs[RS_SHADEMODE]              = 2u; /* GOURAUD */
    rs[RS_ZWRITEENABLE]           = 1u;
    rs[RS_LASTPIXEL]              = 1u;
    rs[RS_SRCBLEND]               = 2u; /* ONE */
    rs[RS_DESTBLEND]              = 1u; /* ZERO */
    rs[RS_CULLMODE]               = 3u; /* CCW */
    rs[RS_ZFUNC]                  = 4u; /* LESSEQUAL */
    rs[RS_ALPHAFUNC]              = 8u; /* ALWAYS */
    rs[RS_FOGSTART]               = f32_to_u32(0.0f);
    rs[RS_FOGEND]                 = f32_to_u32(1.0f);
    rs[RS_FOGDENSITY]             = f32_to_u32(1.0f);
    rs[RS_STENCILFAIL]            = 1u; /* KEEP */
    rs[RS_STENCILZFAIL]           = 1u;
    rs[RS_STENCILPASS]            = 1u;
    rs[RS_STENCILFUNC]            = 8u; /* ALWAYS */
    rs[RS_STENCILMASK]            = 0xFFFFFFFFu;
    rs[RS_STENCILWRITEMASK]       = 0xFFFFFFFFu;
    rs[RS_TEXTUREFACTOR]          = 0xFFFFFFFFu;
    rs[RS_CLIPPING]               = 1u;
    rs[RS_LIGHTING]               = 1u;
    rs[RS_COLORVERTEX]            = 1u;
    rs[RS_LOCALVIEWER]            = 1u;
    rs[RS_DIFFUSEMATERIALSOURCE]  = 1u; /* COLOR1 */
    rs[RS_SPECULARMATERIALSOURCE] = 2u; /* COLOR2 */
    rs[RS_POINTSIZE]              = f32_to_u32(1.0f);
    rs[RS_POINTSIZE_MIN]          = f32_to_u32(0.0f);
    rs[RS_POINTSCALE_A]           = f32_to_u32(1.0f);
    rs[RS_MULTISAMPLEANTIALIAS]   = 1u;
    rs[RS_MULTISAMPLEMASK]        = 0xFFFFFFFFu;
    rs[RS_PATCHSEGMENTS]          = f32_to_u32(1.0f);
    rs[RS_POSITIONORDER]          = 3u; /* CUBIC */
    rs[RS_NORMALORDER]            = 1u; /* LINEAR */
    rs[RS_POINTSIZE_MAX]          = f32_to_u32(64.0f);
    rs[RS_COLORWRITEENABLE]       = 0xFu;
    rs[RS_BLENDOP]                = 1u; /* ADD */

    for (uint32_t s = 0u; s < P_D3D8_MAX_STAGES; s++) {
        uint32_t *t = st->cur.tss[s];
        t[TSS_COLOROP]        = (s == 0u) ? 4u : 1u; /* MODULATE : DISABLE */
        t[TSS_COLORARG1]      = 2u;                  /* TEXTURE */
        t[TSS_COLORARG2]      = 1u;                  /* CURRENT */
        t[TSS_ALPHAOP]        = (s == 0u) ? 2u : 1u; /* SELECTARG1 : DISABLE */
        t[TSS_ALPHAARG1]      = 2u;
        t[TSS_ALPHAARG2]      = 1u;
        t[TSS_TEXCOORDINDEX]  = s;
        t[TSS_ADDRESSU]       = 1u; /* WRAP */
        t[TSS_ADDRESSV]       = 1u;
        t[TSS_ADDRESSW]       = 1u;
        t[TSS_MAGFILTER]      = 1u; /* POINT */
        t[TSS_MINFILTER]      = 1u;
        t[TSS_MIPFILTER]      = 0u; /* NONE */
        t[TSS_MAXANISOTROPY]  = 1u;
        t[TSS_COLORARG0]      = 1u;
        t[TSS_ALPHAARG0]      = 1u;
        t[TSS_RESULTARG]      = 1u;
    }

    p_d3d8_mat_identity(&st->cur.view);
    p_d3d8_mat_identity(&st->cur.projection);
    for (uint32_t i = 0u; i < P_D3D8_MAX_WORLD_MATS; i++) p_d3d8_mat_identity(&st->cur.world[i]);
    for (uint32_t i = 0u; i < P_D3D8_MAX_STAGES; i++)     p_d3d8_mat_identity(&st->cur.texture[i]);
    st->cur.viewport.width  = w;
    st->cur.viewport.height = h;
    st->cur.viewport.min_z  = 0.0f;
    st->cur.viewport.max_z  = 1.0f;

    st->rt_handle                     = bb_h;
    st->ds_handle                     = ds_h;
    st->clip_status.clip_union        = 0u;
    st->clip_status.clip_intersection = 0xFFFFFFFFu;
    d3d8_init_gamma_identity(&st->gamma_ramp);
    st->gamma_custom                  = 0u;
    if (st->rec_sb) {
        bs_mem_host_free(hm, st->rec_sb);
        st->rec_sb = nullptr;
    }
    st->recording = 0u;
    bs_lock_unlock(&st->lock);
}

p_d3d8_state_t *p_d3d8_state_create(p_d3d8_dev_t *dev) {
    if (!dev || !dev->ctx) return nullptr;
    bs_mem_t *hm = dev->ctx->host_mem;
    p_d3d8_state_t *st = (p_d3d8_state_t *)bs_mem_host_calloc(hm, 1u, sizeof(*st));
    if (!st) return nullptr;
    st->dev  = dev;
    st->lock = (bs_lock_t)BS_LOCK_INIT;
    st->sbs  = (d3d8_sb_t **)bs_mem_host_calloc(hm, D3D8_SB_INIT_CAP, sizeof(*st->sbs));
    if (!st->sbs) {
        bs_mem_host_free(hm, st);
        return nullptr;
    }
    st->sb_cap = D3D8_SB_INIT_CAP;
    return st;
}

void p_d3d8_state_destroy(p_d3d8_state_t *st) {
    if (!st || !st->dev || !st->dev->ctx) return;
    bs_mem_t *hm = st->dev->ctx->host_mem;
    if (st->rec_sb) bs_mem_host_free(hm, st->rec_sb);
    for (uint32_t i = 0u; i < st->sb_cap; i++) {
        if (st->sbs[i]) bs_mem_host_free(hm, st->sbs[i]);
    }
    bs_mem_host_free(hm, st->sbs);
    bs_mem_host_free(hm, st);
}

/* ============================================================================
 * State Block Mask Builder, Copy & Recording Helpers
 * ============================================================================ */
static void sb_build_mask(uint32_t sb_type, d3d8_mask_t *m) {
    (void)bs_mem_zero(nullptr, m, sizeof(*m));
    int all = (sb_type == P_D3D8_SBT_ALL);
    int pix = all || (sb_type == P_D3D8_SBT_PIXELSTATE);
    int vtx = all || (sb_type == P_D3D8_SBT_VERTEXSTATE);
    if (all) {
        for (uint32_t s = 1u; s < P_D3D8_RS_MAX; s++) bit_set(m->rs, s);
        for (uint32_t st = 0u; st < P_D3D8_MAX_STAGES; st++) m->tss[st] = 0xFFFFFFFEu;
        for (uint32_t w = 0u; w < 8u; w++) m->world[w] = 0xFFFFFFFFu;
        m->view = m->projection = m->material = m->viewport = 1u;
        m->tex_xform = 0xFFu;
        m->clip_planes = 0x3Fu;
        m->textures = 0xFFu;
        m->streams = 0xFFu;
        m->indices = m->palette = 1u;
    }
    if (pix) {
        for (size_t i = 0u; i < sizeof(kPixelRS) / sizeof(kPixelRS[0]); i++) bit_set(m->rs, kPixelRS[i]);
        uint32_t vtx_tss = (1u << TSS_TEXCOORDINDEX) | (1u << TSS_TEXTURETRANSFORMFLAGS);
        for (uint32_t st = 0u; st < P_D3D8_MAX_STAGES; st++) m->tss[st] |= (~vtx_tss) & 0xFFFFFFFEu;
        m->pixel_shader = 1u;
        m->ps_consts    = 0xFFu;
    }
    if (vtx) {
        for (size_t i = 0u; i < sizeof(kVertexRS) / sizeof(kVertexRS[0]); i++) bit_set(m->rs, kVertexRS[i]);
        uint32_t vtx_tss = (1u << TSS_TEXCOORDINDEX) | (1u << TSS_TEXTURETRANSFORMFLAGS);
        for (uint32_t st = 0u; st < P_D3D8_MAX_STAGES; st++) m->tss[st] |= vtx_tss;
        m->vertex_shader = 1u;
        for (uint32_t k = 0u; k < 3u; k++) m->vs_consts[k] = 0xFFFFFFFFu;
        if (all) m->all_lights = 1u;
        else     m->light_enables_only = 1u;
    }
}

static void sb_copy_masked(const d3d8_mask_t *m, const d3d8_vals_t *src, d3d8_vals_t *dst) {
    for (uint32_t s = 0u; s < P_D3D8_RS_MAX; s++) {
        if (bit_get(m->rs, s)) dst->rs[s] = src->rs[s];
    }
    for (uint32_t st = 0u; st < P_D3D8_MAX_STAGES; st++) {
        if (!m->tss[st]) continue;
        for (uint32_t t = 0u; t < P_D3D8_TSS_MAX; t++) {
            if ((m->tss[st] >> t) & 1u) dst->tss[st][t] = src->tss[st][t];
        }
    }
    if (m->view)       dst->view       = src->view;
    if (m->projection) dst->projection = src->projection;
    for (uint32_t i = 0u; i < P_D3D8_MAX_WORLD_MATS; i++) {
        if (bit_get(m->world, i)) dst->world[i] = src->world[i];
    }
    for (uint32_t i = 0u; i < P_D3D8_MAX_STAGES; i++) {
        if ((m->tex_xform >> i) & 1u) dst->texture[i]     = src->texture[i];
        if ((m->textures >> i) & 1u)  dst->tex_handles[i] = src->tex_handles[i];
        if ((m->streams >> i) & 1u) {
            dst->stream_vbs[i]     = src->stream_vbs[i];
            dst->stream_strides[i] = src->stream_strides[i];
        }
    }
    if (m->material) dst->material = src->material;
    if (m->viewport) dst->viewport = src->viewport;
    for (uint32_t i = 0u; i < P_D3D8_MAX_CLIP_PLANES; i++) {
        if ((m->clip_planes >> i) & 1u) {
            (void)bs_mem_copy(nullptr, dst->clip_planes[i], 16u, src->clip_planes[i], 16u);
        }
    }
    if (m->indices) { dst->ib_handle = src->ib_handle; dst->base_vtx = src->base_vtx; }
    if (m->vertex_shader) { dst->vs_fvf_or_h = src->vs_fvf_or_h; dst->vs_is_handle = src->vs_is_handle; }
    if (m->pixel_shader)  dst->ps_handle = src->ps_handle;
    for (uint32_t r = 0u; r < P_D3D8_MAX_VS_CONSTS; r++) {
        if (bit_get(m->vs_consts, r)) {
            (void)bs_mem_copy(nullptr, dst->vs_consts[r], 16u, src->vs_consts[r], 16u);
        }
    }
    for (uint32_t r = 0u; r < P_D3D8_MAX_PS_CONSTS; r++) {
        if ((m->ps_consts >> r) & 1u) {
            (void)bs_mem_copy(nullptr, dst->ps_consts[r], 16u, src->ps_consts[r], 16u);
        }
    }
    if (m->palette) dst->palette_num = src->palette_num;

    if (m->all_lights) {
        for (uint32_t i = 0u; i < src->light_cnt; i++) {
            if (!src->lights[i].valid) continue;
            d3d8_light_ent_t *d = light_find(dst, src->lights[i].index, 1, nullptr);
            if (d) { d->light = src->lights[i].light; d->enabled = src->lights[i].enabled; }
        }
    } else if (m->light_enables_only) {
        for (uint32_t i = 0u; i < src->light_cnt; i++) {
            if (!src->lights[i].valid) continue;
            d3d8_light_ent_t *d = light_find(dst, src->lights[i].index, 1, nullptr);
            if (d) d->enabled = src->lights[i].enabled;
        }
    } else {
        for (uint32_t i = 0u; i < src->light_cnt && i < D3D8_MAX_TRACKED_LIGHTS; i++) {
            if (!src->lights[i].valid) continue;
            if ((m->light_desc_mask >> i) & 1ull) {
                d3d8_light_ent_t *d = light_find(dst, src->lights[i].index, 1, nullptr);
                if (d) d->light = src->lights[i].light;
            }
            if ((m->light_en_mask >> i) & 1ull) {
                d3d8_light_ent_t *d = light_find(dst, src->lights[i].index, 1, nullptr);
                if (d) d->enabled = src->lights[i].enabled;
            }
        }
    }
}

static uint32_t sb_store(p_d3d8_state_t *st, d3d8_sb_t *sb) {
    bs_mem_t *hm = st->dev->ctx->host_mem;
    uint32_t h = 0u;
    for (uint32_t i = 0u; i < st->sb_cap; i++) {
        if (!st->sbs[i]) { h = i + 1u; break; }
    }
    if (h == 0u) {
        uint32_t ncap = st->sb_cap * 2u;
        d3d8_sb_t **ns = (d3d8_sb_t **)bs_mem_host_calloc(hm, ncap, sizeof(*ns));
        if (!ns) return 0u;
        (void)bs_mem_copy(hm, ns, (size_t)ncap * sizeof(*ns), st->sbs, (size_t)st->sb_cap * sizeof(*ns));
        bs_mem_host_free(hm, st->sbs);
        h          = st->sb_cap + 1u;
        st->sbs    = ns;
        st->sb_cap = ncap;
    }
    st->sbs[h - 1u] = sb;
    return h;
}

/* ============================================================================
 * Public Device State Setters / Getters (with State-Block Recording)
 * ============================================================================ */
static void d3d8_apply_vs_decl_consts_locked(p_d3d8_dev_t *dev, d3d8_vals_t *v, uint32_t vs_h) {
    p_d3d8_decl_const_t dc[P_D3D8_MAX_VS_CONSTS];
    uint32_t n = p_d3d8_shader_get_vs_consts(dev->shaders, vs_h, dc, P_D3D8_MAX_VS_CONSTS);
    for (uint32_t i = 0u; i < n; i++) {
        if (dc[i].reg < P_D3D8_MAX_VS_CONSTS) {
            (void)bs_mem_copy(nullptr, v->vs_consts[dc[i].reg], 16u, dc[i].value, 16u);
        }
    }
}

int p_d3d8_svc_set_render_target(p_d3d8_dev_t *dev, uint32_t rt_tex, uint32_t ds_tex) {
    if (!dev || !dev->state) return P_D3D8_ERR_INVALID;
    p_d3d8_tex_desc_t td;
    uint32_t w = dev->pp.backbuffer_width, h = dev->pp.backbuffer_height;
    if (rt_tex != 0u) {
        if (!p_d3d8_res_get_tex_meta(dev->res, rt_tex, &td, nullptr, nullptr)) return P_D3D8_ERR_INVALID;
        w = td.width;
        h = td.height;
    }
    p_d3d8_draw_flush_pass(dev);
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    st->rt_handle             = rt_tex;
    st->ds_handle             = ds_tex;
    st->cur.viewport.x        = 0u;
    st->cur.viewport.y        = 0u;
    st->cur.viewport.width    = w;
    st->cur.viewport.height   = h;
    st->cur.viewport.min_z    = 0.0f;
    st->cur.viewport.max_z    = 1.0f;
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_render_target(const p_d3d8_dev_t *dev, uint32_t *out_rt, uint32_t *out_ds) {
    if (!dev || !dev->state) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (out_rt) *out_rt = st->rt_handle;
    if (out_ds) *out_ds = st->ds_handle;
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_viewport(p_d3d8_dev_t *dev, const p_d3d8_viewport_t *vp) {
    if (!dev || !dev->state || !vp) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (st->recording && st->rec_sb) {
        st->rec_sb->vals.viewport = *vp;
        st->rec_sb->mask.viewport = 1u;
    } else {
        st->cur.viewport = *vp;
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_viewport(const p_d3d8_dev_t *dev, p_d3d8_viewport_t *out_vp) {
    if (!dev || !dev->state || !out_vp) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    *out_vp = st->cur.viewport;
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_render_state(p_d3d8_dev_t *dev, uint32_t state, uint32_t value) {
    if (!dev || !dev->state || state >= P_D3D8_RS_MAX) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (st->recording && st->rec_sb) {
        st->rec_sb->vals.rs[state] = value;
        bit_set(st->rec_sb->mask.rs, state);
    } else {
        st->cur.rs[state] = value;
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_render_state(const p_d3d8_dev_t *dev, uint32_t state, uint32_t *out_val) {
    if (!dev || !dev->state || state >= P_D3D8_RS_MAX || !out_val) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    *out_val = st->cur.rs[state];
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_tss(p_d3d8_dev_t *dev, uint32_t stage, uint32_t type, uint32_t value) {
    if (!dev || !dev->state || stage >= P_D3D8_MAX_STAGES || type >= P_D3D8_TSS_MAX) {
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (st->recording && st->rec_sb) {
        st->rec_sb->vals.tss[stage][type] = value;
        st->rec_sb->mask.tss[stage] |= 1u << type;
    } else {
        st->cur.tss[stage][type] = value;
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_tss(const p_d3d8_dev_t *dev, uint32_t stage, uint32_t type, uint32_t *out_val) {
    if (!dev || !dev->state || stage >= P_D3D8_MAX_STAGES || type >= P_D3D8_TSS_MAX || !out_val) {
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    *out_val = st->cur.tss[stage][type];
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

static p_d3d8_m4_t *xform_slot(d3d8_vals_t *v, d3d8_mask_t *m, uint32_t state) {
    if (state == P_D3D8_TS_VIEW) {
        if (m) m->view = 1u;
        return &v->view;
    }
    if (state == P_D3D8_TS_PROJECTION) {
        if (m) m->projection = 1u;
        return &v->projection;
    }
    if (state >= P_D3D8_TS_TEXTURE0 && state < P_D3D8_TS_TEXTURE0 + P_D3D8_MAX_STAGES) {
        uint32_t i = state - P_D3D8_TS_TEXTURE0;
        if (m) m->tex_xform |= (uint8_t)(1u << i);
        return &v->texture[i];
    }
    if (state >= P_D3D8_TS_WORLD0 && state < P_D3D8_TS_WORLD0 + P_D3D8_MAX_WORLD_MATS) {
        uint32_t i = state - P_D3D8_TS_WORLD0;
        if (m) bit_set(m->world, i);
        return &v->world[i];
    }
    return nullptr;
}

int p_d3d8_svc_set_transform(p_d3d8_dev_t *dev, uint32_t state, const p_d3d8_matrix_t *mat) {
    if (!dev || !dev->state || !mat) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    p_d3d8_m4_t *dst = (st->recording && st->rec_sb)
                           ? xform_slot(&st->rec_sb->vals, &st->rec_sb->mask, state)
                           : xform_slot(&st->cur, nullptr, state);
    if (!dst) {
        bs_lock_unlock(&st->lock);
        return P_D3D8_ERR_INVALID;
    }
    (void)bs_mem_copy(nullptr, dst->m, sizeof(dst->m), mat->m, sizeof(mat->m));
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_transform(const p_d3d8_dev_t *dev, uint32_t state, p_d3d8_matrix_t *out_mat) {
    if (!dev || !dev->state || !out_mat) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    p_d3d8_m4_t *src = xform_slot(&st->cur, nullptr, state);
    if (!src) {
        bs_lock_unlock(&st->lock);
        return P_D3D8_ERR_INVALID;
    }
    (void)bs_mem_copy(nullptr, out_mat->m, sizeof(out_mat->m), src->m, sizeof(src->m));
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_multiply_transform(p_d3d8_dev_t *dev, uint32_t state, const p_d3d8_matrix_t *mat) {
    if (!dev || !dev->state || !mat) return P_D3D8_ERR_INVALID;
    p_d3d8_m4_t rhs;
    (void)bs_mem_copy(nullptr, rhs.m, sizeof(rhs.m), mat->m, sizeof(mat->m));
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    p_d3d8_m4_t *cur = xform_slot(&st->cur, nullptr, state);
    if (!cur) {
        bs_lock_unlock(&st->lock);
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_m4_t prod;
    /* D3D8 MultiplyTransform pre-multiplies: M_new = mat * M_old */
    p_d3d8_mat_mul(&rhs, cur, &prod);
    if (st->recording && st->rec_sb) {
        p_d3d8_m4_t *dst = xform_slot(&st->rec_sb->vals, &st->rec_sb->mask, state);
        if (dst) *dst = prod;
    } else {
        *cur = prod;
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_material(p_d3d8_dev_t *dev, const p_d3d8_material_t *mat) {
    if (!dev || !dev->state || !mat) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (st->recording && st->rec_sb) {
        st->rec_sb->vals.material = *mat;
        st->rec_sb->mask.material = 1u;
    } else {
        st->cur.material = *mat;
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_material(const p_d3d8_dev_t *dev, p_d3d8_material_t *out_mat) {
    if (!dev || !dev->state || !out_mat) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    *out_mat = st->cur.material;
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_light(p_d3d8_dev_t *dev, uint32_t index, const p_d3d8_light_t *light) {
    if (!dev || !dev->state || !light) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    uint32_t slot = 0u;
    if (st->recording && st->rec_sb) {
        d3d8_light_ent_t *e = light_find(&st->rec_sb->vals, index, 1, &slot);
        if (e) {
            e->light = *light;
            st->rec_sb->mask.light_desc_mask |= 1ull << slot;
        }
    } else {
        d3d8_light_ent_t *e = light_find(&st->cur, index, 1, nullptr);
        if (e) e->light = *light;
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_light(const p_d3d8_dev_t *dev, uint32_t index, p_d3d8_light_t *out_light) {
    if (!dev || !dev->state || !out_light) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    const d3d8_light_ent_t *e = light_find_ro(&st->cur, index);
    if (!e) {
        bs_lock_unlock(&st->lock);
        return P_D3D8_ERR_NOTAVAIL;
    }
    *out_light = e->light;
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_light_enable(p_d3d8_dev_t *dev, uint32_t index, uint32_t enable) {
    if (!dev || !dev->state) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    uint32_t slot = 0u;
    if (st->recording && st->rec_sb) {
        d3d8_light_ent_t *e = light_find(&st->rec_sb->vals, index, 1, &slot);
        if (e) {
            e->enabled = enable ? 1u : 0u;
            st->rec_sb->mask.light_en_mask |= 1ull << slot;
        }
    } else {
        d3d8_light_ent_t *e = light_find(&st->cur, index, 1, nullptr);
        if (e) e->enabled = enable ? 1u : 0u;
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_light_enable(const p_d3d8_dev_t *dev, uint32_t index, uint32_t *out_enable) {
    if (!dev || !dev->state || !out_enable) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    const d3d8_light_ent_t *e = light_find_ro(&st->cur, index);
    *out_enable = (e && e->enabled) ? 1u : 0u;
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_clip_plane(p_d3d8_dev_t *dev, uint32_t index, const float plane[4]) {
    if (!dev || !dev->state || !plane || index >= P_D3D8_MAX_CLIP_PLANES) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (st->recording && st->rec_sb) {
        (void)bs_mem_copy(nullptr, st->rec_sb->vals.clip_planes[index], 16u, plane, 16u);
        st->rec_sb->mask.clip_planes |= (uint8_t)(1u << index);
    } else {
        (void)bs_mem_copy(nullptr, st->cur.clip_planes[index], 16u, plane, 16u);
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_clip_plane(const p_d3d8_dev_t *dev, uint32_t index, float out_plane[4]) {
    if (!dev || !dev->state || !out_plane || index >= P_D3D8_MAX_CLIP_PLANES) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    (void)bs_mem_copy(nullptr, out_plane, 16u, st->cur.clip_planes[index], 16u);
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_clip_status(p_d3d8_dev_t *dev, const p_d3d8_clip_status_t *cs) {
    if (!dev || !dev->state || !cs) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    st->clip_status = *cs;
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_clip_status(const p_d3d8_dev_t *dev, p_d3d8_clip_status_t *out_cs) {
    if (!dev || !dev->state || !out_cs) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    *out_cs = st->clip_status;
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

void p_d3d8_state_merge_clip_status(p_d3d8_state_t *st, uint32_t clip_union, uint32_t clip_inter) {
    if (!st) return;
    bs_lock_lock(&st->lock);
    st->clip_status.clip_union        |= clip_union;
    st->clip_status.clip_intersection &= clip_inter;
    bs_lock_unlock(&st->lock);
}

int p_d3d8_svc_set_texture(p_d3d8_dev_t *dev, uint32_t stage, uint32_t tex_handle) {
    if (!dev || !dev->state || stage >= P_D3D8_MAX_STAGES) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (st->recording && st->rec_sb) {
        st->rec_sb->vals.tex_handles[stage] = tex_handle;
        st->rec_sb->mask.textures |= (uint8_t)(1u << stage);
    } else {
        st->cur.tex_handles[stage] = tex_handle;
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_stream_source(p_d3d8_dev_t *dev, uint32_t stream, uint32_t vb_handle, uint32_t stride) {
    if (!dev || !dev->state || stream >= P_D3D8_MAX_STREAMS) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (st->recording && st->rec_sb) {
        st->rec_sb->vals.stream_vbs[stream]     = vb_handle;
        st->rec_sb->vals.stream_strides[stream] = stride;
        st->rec_sb->mask.streams |= (uint8_t)(1u << stream);
    } else {
        st->cur.stream_vbs[stream]     = vb_handle;
        st->cur.stream_strides[stream] = stride;
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_indices(p_d3d8_dev_t *dev, uint32_t ib_handle, uint32_t base_vtx) {
    if (!dev || !dev->state) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (st->recording && st->rec_sb) {
        st->rec_sb->vals.ib_handle = ib_handle;
        st->rec_sb->vals.base_vtx  = base_vtx;
        st->rec_sb->mask.indices   = 1u;
    } else {
        st->cur.ib_handle = ib_handle;
        st->cur.base_vtx  = base_vtx;
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_vertex_shader(p_d3d8_dev_t *dev, uint32_t fvf_or_handle, uint32_t is_handle) {
    if (!dev || !dev->state) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (st->recording && st->rec_sb) {
        st->rec_sb->vals.vs_fvf_or_h   = fvf_or_handle;
        st->rec_sb->vals.vs_is_handle  = is_handle ? 1u : 0u;
        st->rec_sb->mask.vertex_shader = 1u;
    } else {
        st->cur.vs_fvf_or_h  = fvf_or_handle;
        st->cur.vs_is_handle = is_handle ? 1u : 0u;
        if (is_handle && fvf_or_handle != 0u) {
            d3d8_apply_vs_decl_consts_locked(dev, &st->cur, fvf_or_handle);
        }
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_vs_const(p_d3d8_dev_t *dev, uint32_t reg, const float *data, uint32_t vec4_count) {
    if (!dev || !dev->state || !data || reg >= P_D3D8_MAX_VS_CONSTS ||
        vec4_count > P_D3D8_MAX_VS_CONSTS - reg) {
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (st->recording && st->rec_sb) {
        for (uint32_t i = 0u; i < vec4_count; i++) {
            (void)bs_mem_copy(nullptr, st->rec_sb->vals.vs_consts[reg + i], 16u, data + i * 4u, 16u);
            bit_set(st->rec_sb->mask.vs_consts, reg + i);
        }
    } else {
        (void)bs_mem_copy(nullptr, st->cur.vs_consts[reg], (size_t)vec4_count * 16u,
                          data, (size_t)vec4_count * 16u);
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_vs_const(const p_d3d8_dev_t *dev, uint32_t reg, float *out_data, uint32_t vec4_count) {
    if (!dev || !dev->state || !out_data || reg >= P_D3D8_MAX_VS_CONSTS ||
        vec4_count > P_D3D8_MAX_VS_CONSTS - reg) {
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    (void)bs_mem_copy(nullptr, out_data, (size_t)vec4_count * 16u,
                      st->cur.vs_consts[reg], (size_t)vec4_count * 16u);
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_pixel_shader(p_d3d8_dev_t *dev, uint32_t ps_handle) {
    if (!dev || !dev->state) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (st->recording && st->rec_sb) {
        st->rec_sb->vals.ps_handle    = ps_handle;
        st->rec_sb->mask.pixel_shader = 1u;
    } else {
        st->cur.ps_handle = ps_handle;
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_ps_const(p_d3d8_dev_t *dev, uint32_t reg, const float *data, uint32_t vec4_count) {
    if (!dev || !dev->state || !data || reg >= P_D3D8_MAX_PS_CONSTS ||
        vec4_count > P_D3D8_MAX_PS_CONSTS - reg) {
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (st->recording && st->rec_sb) {
        for (uint32_t i = 0u; i < vec4_count; i++) {
            (void)bs_mem_copy(nullptr, st->rec_sb->vals.ps_consts[reg + i], 16u, data + i * 4u, 16u);
            st->rec_sb->mask.ps_consts |= (uint8_t)(1u << (reg + i));
        }
    } else {
        (void)bs_mem_copy(nullptr, st->cur.ps_consts[reg], (size_t)vec4_count * 16u,
                          data, (size_t)vec4_count * 16u);
    }
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_ps_const(const p_d3d8_dev_t *dev, uint32_t reg, float *out_data, uint32_t vec4_count) {
    if (!dev || !dev->state || !out_data || reg >= P_D3D8_MAX_PS_CONSTS ||
        vec4_count > P_D3D8_MAX_PS_CONSTS - reg) {
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    (void)bs_mem_copy(nullptr, out_data, (size_t)vec4_count * 16u,
                      st->cur.ps_consts[reg], (size_t)vec4_count * 16u);
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_set_gamma_ramp(p_d3d8_dev_t *dev, const p_d3d8_gamma_ramp_t *ramp) {
    if (!dev || !dev->state || !ramp) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    st->gamma_ramp = *ramp;
    int custom = 0;
    for (uint32_t i = 0u; i < 256u; i++) {
        uint16_t id = (uint16_t)(i * 257u);
        if ((ramp->red[i] >> 8) != (id >> 8) || (ramp->green[i] >> 8) != (id >> 8) ||
            (ramp->blue[i] >> 8) != (id >> 8)) {
            custom = 1;
            break;
        }
    }
    st->gamma_custom = (uint8_t)custom;
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

int p_d3d8_svc_get_gamma_ramp(const p_d3d8_dev_t *dev, p_d3d8_gamma_ramp_t *out_ramp) {
    if (!dev || !dev->state || !out_ramp) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    *out_ramp = st->gamma_ramp;
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

/* ============================================================================
 * State Block Service Callbacks
 * ============================================================================ */
int p_d3d8_svc_sb_begin(p_d3d8_dev_t *dev) {
    if (!dev || !dev->state) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_mem_t       *hm = dev->ctx->host_mem;
    bs_lock_lock(&st->lock);
    if (st->recording) {
        bs_lock_unlock(&st->lock);
        return P_D3D8_ERR_INVALID;
    }
    st->rec_sb = (d3d8_sb_t *)bs_mem_host_calloc(hm, 1u, sizeof(*st->rec_sb));
    if (!st->rec_sb) {
        bs_lock_unlock(&st->lock);
        return P_D3D8_ERR_NOMEM;
    }
    st->recording = 1u;
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

uint32_t p_d3d8_svc_sb_end(p_d3d8_dev_t *dev) {
    if (!dev || !dev->state) return 0u;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (!st->recording || !st->rec_sb) {
        bs_lock_unlock(&st->lock);
        return 0u;
    }
    d3d8_sb_t *sb = st->rec_sb;
    st->rec_sb    = nullptr;
    st->recording = 0u;
    uint32_t h    = sb_store(st, sb);
    if (h == 0u) bs_mem_host_free(dev->ctx->host_mem, sb);
    bs_lock_unlock(&st->lock);
    return h;
}

uint32_t p_d3d8_svc_sb_create(p_d3d8_dev_t *dev, uint32_t sb_type) {
    if (!dev || !dev->state || sb_type < P_D3D8_SBT_ALL || sb_type > P_D3D8_SBT_VERTEXSTATE) {
        return 0u;
    }
    p_d3d8_state_t *st = dev->state;
    bs_mem_t       *hm = dev->ctx->host_mem;
    d3d8_sb_t      *sb = (d3d8_sb_t *)bs_mem_host_calloc(hm, 1u, sizeof(*sb));
    if (!sb) return 0u;
    sb_build_mask(sb_type, &sb->mask);
    bs_lock_lock(&st->lock);
    st->cur.palette_num = p_d3d8_svc_palette_get_current(dev);
    sb_copy_masked(&sb->mask, &st->cur, &sb->vals);
    uint32_t h = sb_store(st, sb);
    if (h == 0u) bs_mem_host_free(hm, sb);
    bs_lock_unlock(&st->lock);
    return h;
}

int p_d3d8_svc_sb_apply(p_d3d8_dev_t *dev, uint32_t sb_handle) {
    if (!dev || !dev->state || sb_handle == 0u) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (sb_handle > st->sb_cap || !st->sbs[sb_handle - 1u]) {
        bs_lock_unlock(&st->lock);
        return P_D3D8_ERR_INVALID;
    }
    const d3d8_sb_t *sb = st->sbs[sb_handle - 1u];
    sb_copy_masked(&sb->mask, &sb->vals, &st->cur);
    if (sb->mask.vertex_shader && st->cur.vs_is_handle && st->cur.vs_fvf_or_h != 0u) {
        d3d8_apply_vs_decl_consts_locked(dev, &st->cur, st->cur.vs_fvf_or_h);
    }
    int      restore_pal = sb->mask.palette;
    uint32_t pal_num     = st->cur.palette_num;
    bs_lock_unlock(&st->lock);
    if (restore_pal) (void)p_d3d8_svc_palette_set_current(dev, pal_num);
    return P_D3D8_OK;
}

int p_d3d8_svc_sb_capture(p_d3d8_dev_t *dev, uint32_t sb_handle) {
    if (!dev || !dev->state || sb_handle == 0u) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (sb_handle > st->sb_cap || !st->sbs[sb_handle - 1u]) {
        bs_lock_unlock(&st->lock);
        return P_D3D8_ERR_INVALID;
    }
    d3d8_sb_t *sb       = st->sbs[sb_handle - 1u];
    st->cur.palette_num = p_d3d8_svc_palette_get_current(dev);
    sb_copy_masked(&sb->mask, &st->cur, &sb->vals);
    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

void p_d3d8_svc_sb_delete(p_d3d8_dev_t *dev, uint32_t sb_handle) {
    if (!dev || !dev->state || sb_handle == 0u) return;
    p_d3d8_state_t *st = dev->state;
    bs_lock_lock(&st->lock);
    if (sb_handle <= st->sb_cap && st->sbs[sb_handle - 1u]) {
        bs_mem_host_free(dev->ctx->host_mem, st->sbs[sb_handle - 1u]);
        st->sbs[sb_handle - 1u] = nullptr;
    }
    bs_lock_unlock(&st->lock);
}

/* ============================================================================
 * Fixed-Function & Programmable Uniform / Key Packer (Exact CleanDA Parity)
 * ============================================================================ */
static uint32_t stage_op_arg_mask(uint32_t op) {
    if (op <= 1u) return 0u;          /* DISABLE */
    if (op == 2u) return 2u;          /* SELECTARG1 */
    if (op == 3u) return 4u;          /* SELECTARG2 */
    if (op == 25u || op == 26u) return 7u; /* MULTIPLYADD / LERP */
    return 6u;                        /* ARG1 + ARG2 */
}

static uint8_t norm_arg(uint32_t a) {
    uint32_t src = a & 0xFu;
    if (src > 5u) src = 1u;
    return (uint8_t)(src | (a & 0x30u));
}

static uint32_t border_color_for_fmt(uint32_t c, uint32_t d3d_fmt) {
    uint32_t a = c & 0xFF000000u, r = (c >> 16) & 0xFFu;
    if (d3d_fmt == P_D3D8_FMT_L8)   return 0xFF000000u | (r << 16) | (r << 8) | r;
    if (d3d_fmt == P_D3D8_FMT_A8L8) return a | (r << 16) | (r << 8) | r;
    if (d3d_fmt == P_D3D8_FMT_A8)   return a;
    return c;
}

static int w_depth_range(const p_d3d8_m4_t *p, float *out_near, float *out_far) {
    float m33 = p->m[10], m34 = p->m[11], m43 = p->m[14], m44 = p->m[15];
    if (m34 == 0.0f || m33 == 0.0f || m33 == m34) return 0;
    float zn = -m43 / m33, zf = (m44 - m43) / (m33 - m34);
    float wn = zn * m34 + m44, wf = zf * m34 + m44;
    if (!isfinite(wn) || !isfinite(wf) || wf == wn) return 0;
    *out_near = wn;
    *out_far  = wf;
    return 1;
}

static uint32_t pack_shader_blend_word(const uint32_t *rs) {
    if (!rs[RS_ALPHABLENDENABLE]) return 0u;
    static const uint8_t kBf[14] = { 1u, 0u, 1u, 2u, 3u, 4u, 5u, 8u, 9u, 6u, 7u, 10u, 4u, 5u };
    static const uint8_t kBo[6]  = { 0u, 0u, 1u, 2u, 3u, 4u };
    uint32_t sb = rs[RS_SRCBLEND], db = rs[RS_DESTBLEND], bo = rs[RS_BLENDOP];
    uint32_t sf = (sb <= 13u) ? kBf[sb] : 1u;
    uint32_t df = (db <= 13u) ? kBf[db] : 0u;
    if (sb == 12u)      { sf = 4u; df = 5u; }
    else if (sb == 13u) { sf = 5u; df = 4u; }
    uint32_t op = (bo <= 5u) ? kBo[bo] : 0u;
    return 1u | (sf << 1) | (df << 6) | (op << 11) | (sf << 14) | (df << 19) | (op << 24);
}

static void pack_lights_vs(const d3d8_vals_t *v, p_d3d8_ffp_vs_u_t *vu, uint8_t *out_cnt) {
    uint32_t n = 0u;
    for (uint32_t i = 0u; i < v->light_cnt && n < P_D3D8_MAX_LIGHTS; i++) {
        if (!v->lights[i].valid || !v->lights[i].enabled) continue;
        const p_d3d8_light_t *l = &v->lights[i].light;
        p_d3d8_light_u_t     *o = &vu->lights[n++];
        (void)bs_mem_copy(nullptr, o->diffuse.v, 16u, l->diffuse, 16u);
        (void)bs_mem_copy(nullptr, o->specular.v, 16u, l->specular, 16u);
        (void)bs_mem_copy(nullptr, o->ambient.v, 16u, l->ambient, 16u);
        float p_in[4] = { l->position[0], l->position[1], l->position[2], 1.0f }, p_out[4];
        p_d3d8_mat_xform4(p_in, &v->view, p_out);
        o->position.v[0] = p_out[0]; o->position.v[1] = p_out[1];
        o->position.v[2] = p_out[2]; o->position.v[3] = (float)l->type;
        float d_in[4] = { l->direction[0], l->direction[1], l->direction[2], 0.0f }, d_out[4];
        p_d3d8_mat_xform4(d_in, &v->view, d_out);
        float len = sqrtf(d_out[0] * d_out[0] + d_out[1] * d_out[1] + d_out[2] * d_out[2]);
        if (len > 0.0f) { d_out[0] /= len; d_out[1] /= len; d_out[2] /= len; }
        o->direction.v[0] = d_out[0]; o->direction.v[1] = d_out[1];
        o->direction.v[2] = d_out[2]; o->direction.v[3] = l->range;
        o->attenuation.v[0] = l->attenuation[0]; o->attenuation.v[1] = l->attenuation[1];
        o->attenuation.v[2] = l->attenuation[2]; o->attenuation.v[3] = l->falloff;
        o->spot.v[0] = cosf(l->theta * 0.5f);
        o->spot.v[1] = cosf(l->phi * 0.5f);
    }
    vu->flags.v[1] = n;
    *out_cnt       = (uint8_t)n;
}

static void pack_stages_and_smps(const p_d3d8_dev_t *dev, const d3d8_vals_t *v, int vs_prog,
                                 int ps_prog, p_d3d8_packed_draw_t *out) {
    uint32_t d3d_fmts[P_D3D8_MAX_STAGES] = { 0 };
    uint32_t active = 0u;
    int      stopped = 0;

    for (uint32_t i = 0u; i < P_D3D8_MAX_STAGES; i++) {
        uint32_t th = v->tex_handles[i];
        out->tex_handles[i] = th;
        p_d3d8_tex_desc_t td;
        const p_d3d8_fmt_info_t *fi = nullptr;
        uint8_t kind = 0u;
        uint32_t mips = 1u;
        uint8_t alpha0 = 0u;
        if (th != 0u && p_d3d8_res_get_tex_meta(dev->res, th, &td, &fi, nullptr)) {
            if (td.rtype == P_D3D8_RTYPE_CUBETEXTURE)        kind = 2u;
            else if (td.rtype == P_D3D8_RTYPE_VOLUMETEXTURE) kind = 3u;
            else                                             kind = 1u;
            d3d_fmts[i] = td.format;
            mips        = td.mip_levels ? td.mip_levels : 1u;
            if (fi && (fi->mtl_fmt == 1u || fi->mtl_fmt == 41u || fi->mtl_fmt == 42u)) alpha0 = 1u;
        }
        out->tex_kinds[i] = kind;

        const uint32_t *t = v->tss[i];
        uint32_t cop = (t[TSS_COLOROP] >= 1u && t[TSS_COLOROP] <= 26u) ? t[TSS_COLOROP] : 1u;
        uint32_t aop = (t[TSS_ALPHAOP] >= 1u && t[TSS_ALPHAOP] <= 26u) ? t[TSS_ALPHAOP] : 1u;
        uint8_t  ca0 = norm_arg(t[TSS_COLORARG0]), ca1 = norm_arg(t[TSS_COLORARG1]), ca2 = norm_arg(t[TSS_COLORARG2]);
        uint8_t  aa0 = norm_arg(t[TSS_ALPHAARG0]), aa1 = norm_arg(t[TSS_ALPHAARG1]), aa2 = norm_arg(t[TSS_ALPHAARG2]);
        if (aop >= 18u && aop <= 21u) { aop = 2u; aa1 = 1u; } /* color-only ops as ALPHAOP -> SELECTARG1(CURRENT) */

        if (!stopped) {
            if (cop == 1u) {
                stopped = 1;
            } else if (kind == 0u) {
                uint32_t am = stage_op_arg_mask(cop);
                if (((am & 1u) && (ca0 & 0xFu) == 2u) || ((am & 2u) && (ca1 & 0xFu) == 2u) ||
                    ((am & 4u) && (ca2 & 0xFu) == 2u)) {
                    stopped = 1;
                }
            }
            if (!stopped) active = i + 1u;
        }

        uint32_t res_arg = ((t[TSS_RESULTARG] & 0xFu) == 5u) ? 5u : 1u;
        uint32_t ttff    = t[TSS_TEXTURETRANSFORMFLAGS];
        uint32_t tcnt    = (ttff & 0xFFu) > 4u ? 4u : (ttff & 0xFFu);
        uint32_t proj    = (ttff & 256u) ? 1u : 0u;
        uint32_t b_axes  = (kind == 1u)
                               ? ((t[TSS_ADDRESSU] == 4u ? 1u : 0u) | (t[TSS_ADDRESSV] == 4u ? 2u : 0u))
                               : 0u;
        float lod_bias   = u32_to_f32(t[TSS_MIPMAPLODBIAS]);

        uint32_t cw = cop | ((uint32_t)ca1 << 8) | ((uint32_t)ca2 << 16) | ((uint32_t)ca0 << 24);
        uint32_t aw = aop | ((uint32_t)aa1 << 8) | ((uint32_t)aa2 << 16) | ((uint32_t)aa0 << 24);
        uint32_t ew = res_arg | ((uint32_t)kind << 8) | (proj << 16) | ((tcnt & 0xFu) << 20) | (b_axes << 25);

        p_d3d8_stage_u_t *su = &out->fs_u.stages[i];
        su->ops.v[0] = cw;
        su->ops.v[1] = aw;
        su->ops.v[2] = ew;
        su->ops.v[3] = t[TSS_MIPMAPLODBIAS];
        su->bump.v[0]   = u32_to_f32(t[TSS_BUMPENVMAT00]);
        su->bump.v[1]   = u32_to_f32(t[TSS_BUMPENVMAT01]);
        su->bump.v[2]   = u32_to_f32(t[TSS_BUMPENVMAT10]);
        su->bump.v[3]   = u32_to_f32(t[TSS_BUMPENVMAT11]);
        su->bump_l.v[0] = u32_to_f32(t[TSS_BUMPENVLSCALE]);
        su->bump_l.v[1] = u32_to_f32(t[TSS_BUMPENVLOFFSET]);
        su->bump_l.v[2] = u32_to_f32(border_color_for_fmt(t[TSS_BORDERCOLOR], d3d_fmts[i]));

        uint32_t tci = t[TSS_TEXCOORDINDEX];
        uint32_t tgen = 0u;
        if ((tci & 0xFFFF0000u) == 0x00010000u)      tgen = 1u;
        else if ((tci & 0xFFFF0000u) == 0x00020000u) tgen = 2u;
        else if ((tci & 0xFFFF0000u) == 0x00030000u) tgen = 3u;
        const p_d3d8_vtx_elem_t *te = &out->layout.reg[7u + (tci & 7u)];
        out->vs_u.texcoord[i].v[0] = (tci & 7u) | (tgen << 16);
        out->vs_u.texcoord[i].v[1] = tcnt;
        out->vs_u.texcoord[i].v[2] = te->present ? kVtxFmtComps[te->fmt] : 0u;

        uint32_t wset = vs_prog ? i : (tci & 7u);
        out->pso_key.wrap_bits |= (v->rs[RS_WRAP0 + wset] & 0xFu) << (4u * i);
        if (b_axes != 0u && (ps_prog || i < active)) out->pso_key.border_mask |= (uint8_t)(1u << i);
        if (!ps_prog && i < active) {
            out->pso_key.stage_color[i] = cw;
            out->pso_key.stage_alpha[i] = aw;
            out->pso_key.stage_extra[i] = ew | ((lod_bias != 0.0f) ? (1u << 24) : 0u);
        }

        p_d3d8_smp_key_t *sk = &out->smp_keys[i];
        sk->min_filter    = (uint8_t)t[TSS_MINFILTER];
        sk->mag_filter    = (uint8_t)t[TSS_MAGFILTER];
        sk->mip_filter    = (uint8_t)t[TSS_MIPFILTER];
        sk->addr_u        = (uint8_t)t[TSS_ADDRESSU];
        sk->addr_v        = (uint8_t)t[TSS_ADDRESSV];
        sk->addr_w        = (uint8_t)t[TSS_ADDRESSW];
        sk->max_aniso     = (uint8_t)(t[TSS_MAXANISOTROPY] > 16u ? 16u : (t[TSS_MAXANISOTROPY] ? t[TSS_MAXANISOTROPY] : 1u));
        sk->border_mode   = 0u; /* TransparentBlack; shader mixes exact D3DTSS_BORDERCOLOR */
        sk->alpha0_tex    = alpha0;
        uint32_t ml       = t[TSS_MAXMIPLEVEL];
        sk->max_mip_level = (uint8_t)((ml < mips) ? ml : (mips - 1u));
        sk->lod_bias_bits = 0u; /* Shader applies exact per-stage D3DTSS_MIPMAPLODBIAS */
    }
    out->fs_u.flags.v[0]       = active;
    out->pso_key.active_stages = ps_prog ? 0u : (uint8_t)active;
    out->pso_key.texcoords     = (uint8_t)(ps_prog ? P_D3D8_MAX_STAGES : active);
}

int p_d3d8_state_pack_draw(const p_d3d8_dev_t *dev, uint32_t prim_type,
                           uint32_t override_stride0, p_d3d8_packed_draw_t *out) {
    if (!dev || !dev->state || !out) return P_D3D8_ERR_INVALID;
    p_d3d8_state_t *st = dev->state;
    bs_mem_t       *hm = dev->ctx->host_mem;
    (void)bs_mem_zero(hm, out, sizeof(*out));

    bs_lock_lock(&st->lock);
    const d3d8_vals_t *v = &st->cur;
    const uint32_t    *rs = v->rs;

    int vs_prog = 0;
    if (v->vs_is_handle) {
        if (!p_d3d8_shader_get_vs_layout(dev->shaders, v->vs_fvf_or_h, &out->layout, &vs_prog)) {
            bs_lock_unlock(&st->lock);
            return P_D3D8_ERR_INVALID;
        }
        out->vs_handle = v->vs_fvf_or_h;
    } else {
        if (!p_d3d8_layout_from_fvf(v->vs_fvf_or_h, &out->layout)) {
            bs_lock_unlock(&st->lock);
            return P_D3D8_ERR_INVALID;
        }
    }
    int ps_prog        = (v->ps_handle != 0u) ? 1 : 0;
    out->ps_handle     = v->ps_handle;
    out->vs_is_prog    = (uint8_t)vs_prog;
    out->ps_is_prog    = (uint8_t)ps_prog;
    out->pretransformed = out->layout.pretransformed;
    out->rt_handle     = st->rt_handle;
    out->ds_handle     = st->ds_handle;
    out->ib_handle     = v->ib_handle;
    out->base_vtx      = v->base_vtx;
    out->vp            = v->viewport;
    out->stencil_ref   = rs[RS_STENCILREF] & 0xFFu;
    out->fill_mode     = rs[RS_FILLMODE];
    out->cull_mode     = (rs[RS_CULLMODE] == 2u) ? BS_CORE_CULL_FRONT
                       : (rs[RS_CULLMODE] == 3u) ? BS_CORE_CULL_BACK
                                                 : BS_CORE_CULL_NONE;

    for (uint32_t i = 0u; i < P_D3D8_MAX_STREAMS; i++) {
        out->stream_vbs[i]     = v->stream_vbs[i];
        out->stream_strides[i] = v->stream_strides[i];
    }
    if (override_stride0 != 0u) out->stream_strides[0] = override_stride0;

    p_d3d8_tex_desc_t rt_d, ds_d;
    const p_d3d8_fmt_info_t *rt_f = nullptr, *ds_f = nullptr;
    if (!out->rt_handle || !p_d3d8_res_get_tex_meta(dev->res, out->rt_handle, &rt_d, &rt_f, nullptr)) {
        bs_lock_unlock(&st->lock);
        return P_D3D8_ERR_INVALID;
    }
    int has_ds = (out->ds_handle != 0u &&
                  p_d3d8_res_get_tex_meta(dev->res, out->ds_handle, &ds_d, &ds_f, nullptr));

    /* Vertex uniforms */
    p_d3d8_ffp_vs_u_t *vu = &out->vs_u;
    p_d3d8_mat_mul(&v->world[0], &v->view, &vu->world_view);
    vu->projection = v->projection;
    p_d3d8_mat_normal(&vu->world_view, &vu->normal_matrix);
    for (uint32_t i = 0u; i < P_D3D8_MAX_STAGES; i++) vu->texture[i] = v->texture[i];

    (void)bs_mem_copy(nullptr, vu->material_diffuse.v,  16u, v->material.diffuse,  16u);
    (void)bs_mem_copy(nullptr, vu->material_ambient.v,  16u, v->material.ambient,  16u);
    (void)bs_mem_copy(nullptr, vu->material_specular.v, 16u, v->material.specular, 16u);
    (void)bs_mem_copy(nullptr, vu->material_emissive.v, 16u, v->material.emissive, 16u);
    vu->global_ambient = d3d_color_to_f4(rs[RS_AMBIENT]);
    float zb = -(float)(rs[RS_ZBIAS] > 16u ? 16u : rs[RS_ZBIAS]) / 65535.0f;
    vu->misc.v[0] = v->material.power;
    vu->misc.v[1] = zb;
    vu->misc.v[2] = u32_to_f32(rs[RS_POINTSIZE]);
    vu->misc.v[3] = u32_to_f32(rs[RS_POINTSIZE_MAX]);
    vu->point.v[0] = u32_to_f32(rs[RS_POINTSCALE_A]);
    vu->point.v[1] = u32_to_f32(rs[RS_POINTSCALE_B]);
    vu->point.v[2] = u32_to_f32(rs[RS_POINTSCALE_C]);
    vu->point.v[3] = u32_to_f32(rs[RS_POINTSIZE_MIN]);

    uint32_t tfog = (rs[RS_FOGTABLEMODE] <= 3u) ? rs[RS_FOGTABLEMODE] : 0u;
    uint32_t vfog = (rs[RS_FOGVERTEXMODE] <= 3u) ? rs[RS_FOGVERTEXMODE] : 0u;
    vu->fog.v[0] = u32_to_f32(rs[RS_FOGSTART]);
    vu->fog.v[1] = u32_to_f32(rs[RS_FOGEND]);
    vu->fog.v[2] = u32_to_f32(rs[RS_FOGDENSITY]);
    vu->fog.v[3] = (rs[RS_FOGENABLE] && tfog == 0u) ? (float)vfog : 0.0f;

    vu->viewport.v[0]    = (float)v->viewport.x;
    vu->viewport.v[1]    = (float)v->viewport.y;
    vu->viewport.v[2]    = (float)v->viewport.width;
    vu->viewport.v[3]    = (float)v->viewport.height;
    vu->depth_range.v[0] = v->viewport.min_z;
    vu->depth_range.v[1] = v->viewport.max_z;

    uint32_t vflags = 0u;
    if (out->layout.pretransformed)                 vflags |= P_D3D8_VS_PRETRANSFORMED;
    if (rs[RS_LIGHTING] && !out->layout.pretransformed) vflags |= P_D3D8_VS_LIGHTING;
    if (rs[RS_NORMALIZENORMALS])                    vflags |= P_D3D8_VS_NORMALIZE;
    if (rs[RS_LOCALVIEWER])                         vflags |= P_D3D8_VS_LOCAL_VIEWER;
    if (rs[RS_SPECULARENABLE])                      vflags |= P_D3D8_VS_SPECULAR;
    if (rs[RS_RANGEFOGENABLE])                      vflags |= P_D3D8_VS_RANGE_FOG;
    if (rs[RS_COLORVERTEX])                         vflags |= P_D3D8_VS_COLOR_VERTEX;
    if (rs[RS_POINTSCALEENABLE])                    vflags |= P_D3D8_VS_POINT_SCALE;
    vu->flags.v[0] = vflags;

    uint32_t vbf = rs[RS_VERTEXBLEND];
    if (!out->layout.pretransformed && ((vbf >= 1u && vbf <= 3u) || vbf == 256u)) {
        uint32_t bw  = (vbf == 256u) ? 0u : vbf;
        int      idx = rs[RS_INDEXEDVERTEXBLEND] != 0u;
        vu->flags.v[2] = (bw & 3u) | P_D3D8_VS_BLEND_ON | (idx ? P_D3D8_VS_BLEND_INDEXED : 0u);
        out->blend_mat_cnt = idx ? P_D3D8_MAX_WORLD_MATS : (bw + 1u);
        vu->flags.v[2] |= ((out->blend_mat_cnt - 1u) << 16);
    } else if (!out->layout.pretransformed && vbf == 255u) {
        vu->flags.v[2] = P_D3D8_VS_TWEEN;
        vu->tween.v[0] = u32_to_f32(rs[RS_TWEENFACTOR]);
    }
    vu->flags.v[3] = (rs[RS_DIFFUSEMATERIALSOURCE] & 3u) |
                     ((rs[RS_SPECULARMATERIALSOURCE] & 3u) << 2) |
                     ((rs[RS_AMBIENTMATERIALSOURCE] & 3u) << 4) |
                     ((rs[RS_EMISSIVEMATERIALSOURCE] & 3u) << 6);

    for (uint32_t r = 0u; r < P_D3D8_VTX_NUM_REGS; r++) {
        vu->element[r].v[0] = out->layout.reg[r].present ? 1u : 0u;
        vu->element[r].v[1] = out->layout.reg[r].stream;
        vu->element[r].v[2] = out->layout.reg[r].offset;
        vu->element[r].v[3] = out->layout.reg[r].fmt;
    }
    for (uint32_t i = 0u; i < P_D3D8_MAX_STREAMS; i++) {
        vu->stride[i >> 2].v[i & 3u] = out->stream_strides[i];
    }

    uint8_t active_lights = 0u;
    if (vflags & P_D3D8_VS_LIGHTING) pack_lights_vs(v, vu, &active_lights);

    uint8_t cp_cnt = 0u;
    if (rs[RS_CLIPPING] && (!out->layout.pretransformed || vs_prog)) {
        uint32_t cmask = rs[RS_CLIPPLANEENABLE] & 0x3Fu;
        if (cmask != 0u) {
            p_d3d8_m4_t inv_t;
            p_d3d8_mat_identity(&inv_t);
            if (!vs_prog) {
                p_d3d8_m4_t inv;
                if (p_d3d8_mat_inv(&v->view, &inv)) {
                    for (int r = 0; r < 4; r++) {
                        for (int c = 0; c < 4; c++) inv_t.m[r * 4 + c] = inv.m[c * 4 + r];
                    }
                }
            }
            for (uint32_t i = 0u; i < P_D3D8_MAX_CLIP_PLANES; i++) {
                if ((cmask >> i) & 1u) {
                    if (vs_prog) (void)bs_mem_copy(nullptr, vu->clip_planes[cp_cnt].v, 16u, v->clip_planes[i], 16u);
                    else         p_d3d8_mat_xform4(v->clip_planes[i], &inv_t, vu->clip_planes[cp_cnt].v);
                    cp_cnt++;
                }
            }
        }
    }

    /* Fragment uniforms + PSO / DS / Sampler keys */
    p_d3d8_pso_key_t *pk = &out->pso_key;
    pk->kind             = (uint8_t)((vs_prog ? 1u : 0u) | (ps_prog ? 2u : 0u));
    pk->color_mtl_fmt    = rt_f->mtl_fmt;
    pk->depth_mtl_fmt    = has_ds ? ds_f->mtl_fmt : 0u;
    pk->sample_count     = rt_d.sample_count ? (uint8_t)rt_d.sample_count : 1u;
    pk->blend_enable     = rs[RS_ALPHABLENDENABLE] ? 1u : 0u;
    pk->src_blend        = pk->blend_enable ? (uint8_t)rs[RS_SRCBLEND] : 2u;
    pk->dst_blend        = pk->blend_enable ? (uint8_t)rs[RS_DESTBLEND] : 1u;
    pk->blend_op         = pk->blend_enable ? (uint8_t)rs[RS_BLENDOP] : 1u;
    pk->color_write_mask = (uint8_t)(rs[RS_COLORWRITEENABLE] & 0xFu);
    pk->has_spec         = 1u;
    pk->flat             = (rs[RS_SHADEMODE] == 1u) ? 1u : 0u;
    pk->lights           = active_lights;
    pk->alpha_func       = rs[RS_ALPHATESTENABLE] ? (uint8_t)((rs[RS_ALPHAFUNC] >= 1u && rs[RS_ALPHAFUNC] <= 8u) ? rs[RS_ALPHAFUNC] : 8u) : 0u;
    uint32_t fflags      = (rs[RS_FOGENABLE] ? (P_D3D8_FS_FOG | (tfog ? P_D3D8_FS_TABLE_FOG : 0u)) : 0u) |
                           (rs[RS_SPECULARENABLE] ? P_D3D8_FS_SPECULAR_ADD : 0u) |
                           (pk->flat ? P_D3D8_FS_FLAT_SHADING : 0u);
    pk->fs_flags         = (uint8_t)fflags;
    pk->point_sprite     = (rs[RS_POINTSPRITEENABLE] && prim_type == P_D3D8_PT_POINTLIST) ? 1u : 0u;
    pk->clip_planes      = cp_cnt;

    int is_lines = (prim_type == P_D3D8_PT_LINELIST || prim_type == P_D3D8_PT_LINESTRIP);
    uint32_t lrep = rs[RS_LINEPATTERN] & 0xFFFFu;
    uint32_t lpat = rs[RS_LINEPATTERN] >> 16;
    pk->line_pattern = (is_lines && lrep != 0u && lpat != 0xFFFFu) ? 1u : 0u;
    pk->line_extend  = (is_lines && rs[RS_LASTPIXEL]) ? 1u : 0u;

    if (rs[RS_DITHERENABLE]) {
        pk->dither_layout = (rt_f->mtl_fmt == 40u) ? 1u : ((rt_f->mtl_fmt == 43u) ? 2u : 0u);
    }
    if (pk->dither_layout) pk->shader_blend_word = pack_shader_blend_word(rs);

    float wn = 0.0f, wf = 0.0f;
    if (has_ds && rs[RS_ZENABLE] == 2u && w_depth_range(&v->projection, &wn, &wf)) {
        pk->w_depth                  = 1u;
        out->fs_u.w_depth.v[0]       = wn;
        out->fs_u.w_depth.v[1]       = 1.0f / (wf - wn);
        out->fs_u.w_depth.v[2]       = zb;
        out->fs_u.depth_range.v[0]   = v->viewport.min_z;
        out->fs_u.depth_range.v[1]   = v->viewport.max_z;
    }

    pack_stages_and_smps(dev, v, vs_prog, ps_prog, out);

    out->fs_u.texture_factor    = d3d_color_to_f4(rs[RS_TEXTUREFACTOR]);
    out->fs_u.fog_color         = d3d_color_to_f4(rs[RS_FOGCOLOR]);
    out->fs_u.fog.v[0]          = u32_to_f32(rs[RS_FOGSTART]);
    out->fs_u.fog.v[1]          = u32_to_f32(rs[RS_FOGEND]);
    out->fs_u.fog.v[2]          = u32_to_f32(rs[RS_FOGDENSITY]);
    out->fs_u.fog.v[3]          = (float)tfog;
    out->fs_u.flags.v[1]        = pk->alpha_func;
    out->fs_u.flags.v[2]        = f32_to_u32((float)(rs[RS_ALPHAREF] & 0xFFu) / 255.0f);
    out->fs_u.flags.v[3]        = fflags;
    out->fs_u.line_pattern.v[0] = lpat;
    out->fs_u.line_pattern.v[1] = lrep;

    /* Depth-stencil key */
    out->ds_key.z_enable       = (has_ds && rs[RS_ZENABLE] != 0u) ? 1u : 0u;
    out->ds_key.z_write        = (out->ds_key.z_enable && rs[RS_ZWRITEENABLE]) ? 1u : 0u;
    out->ds_key.z_func         = (uint8_t)rs[RS_ZFUNC];
    out->ds_key.stencil_enable = (has_ds && (ds_f->flags & P_D3D8_FMT_FLAG_STENCIL) && rs[RS_STENCILENABLE]) ? 1u : 0u;
    out->ds_key.stencil_fail   = (uint8_t)rs[RS_STENCILFAIL];
    out->ds_key.stencil_zfail  = (uint8_t)rs[RS_STENCILZFAIL];
    out->ds_key.stencil_pass   = (uint8_t)rs[RS_STENCILPASS];
    out->ds_key.stencil_func   = (uint8_t)rs[RS_STENCILFUNC];
    out->ds_key.stencil_rmask  = (uint8_t)(rs[RS_STENCILMASK] & 0xFFu);
    out->ds_key.stencil_wmask  = (uint8_t)(rs[RS_STENCILWRITEMASK] & 0xFFu);

    bs_lock_unlock(&st->lock);
    return P_D3D8_OK;
}

void p_d3d8_state_get_vs_consts(const p_d3d8_state_t *st, float out[P_D3D8_MAX_VS_CONSTS * 4u]) {
    if (!st || !out) return;
    p_d3d8_state_t *ms = (p_d3d8_state_t *)st;
    bs_lock_lock(&ms->lock);
    (void)bs_mem_copy(nullptr, out, P_D3D8_MAX_VS_CONSTS * 16u, st->cur.vs_consts, P_D3D8_MAX_VS_CONSTS * 16u);
    bs_lock_unlock(&ms->lock);
}

void p_d3d8_state_get_ps_consts(const p_d3d8_dev_t *dev, uint32_t ps_handle,
                                float out[P_D3D8_MAX_PS_CONSTS * 4u]) {
    if (!dev || !dev->state || !out) return;
    p_d3d8_state_t *ms = dev->state;
    bs_lock_lock(&ms->lock);
    (void)bs_mem_copy(nullptr, out, P_D3D8_MAX_PS_CONSTS * 16u, ms->cur.ps_consts, P_D3D8_MAX_PS_CONSTS * 16u);
    bs_lock_unlock(&ms->lock);
    if (ps_handle != 0u) {
        p_d3d8_decl_const_t defs[P_D3D8_MAX_PS_CONSTS];
        uint32_t n = p_d3d8_shader_get_ps_defs(dev->shaders, ps_handle, defs, P_D3D8_MAX_PS_CONSTS);
        for (uint32_t i = 0u; i < n; i++) {
            if (defs[i].reg < P_D3D8_MAX_PS_CONSTS) {
                (void)bs_mem_copy(nullptr, out + defs[i].reg * 4u, 16u, defs[i].value, 16u);
            }
        }
    }
}

uint32_t p_d3d8_state_build_blend_palette(const p_d3d8_state_t *st, uint32_t count,
                                          p_d3d8_blend_mat_t *out) {
    if (!st || !out || count == 0u) return 0u;
    if (count > P_D3D8_MAX_WORLD_MATS) count = P_D3D8_MAX_WORLD_MATS;
    p_d3d8_state_t *ms = (p_d3d8_state_t *)st;
    bs_lock_lock(&ms->lock);
    for (uint32_t i = 0u; i < count; i++) {
        p_d3d8_mat_mul(&st->cur.world[i], &st->cur.view, &out[i].world_view);
        p_d3d8_mat_normal(&out[i].world_view, &out[i].normal_matrix);
    }
    bs_lock_unlock(&ms->lock);
    return count;
}

int p_d3d8_state_has_custom_gamma(const p_d3d8_state_t *st, p_d3d8_gamma_ramp_t *out) {
    if (!st) return 0;
    p_d3d8_state_t *ms = (p_d3d8_state_t *)st;
    bs_lock_lock(&ms->lock);
    int custom = st->gamma_custom ? 1 : 0;
    if (custom && out) *out = st->gamma_ramp;
    bs_lock_unlock(&ms->lock);
    return custom;
}

void p_d3d8_state_get_targets(const p_d3d8_state_t *st, uint32_t *out_rt, uint32_t *out_ds) {
    if (!st) return;
    p_d3d8_state_t *ms = (p_d3d8_state_t *)st;
    bs_lock_lock(&ms->lock);
    if (out_rt) *out_rt = st->rt_handle;
    if (out_ds) *out_ds = st->ds_handle;
    bs_lock_unlock(&ms->lock);
}

uint32_t p_d3d8_state_get_rs_raw(const p_d3d8_state_t *st, uint32_t rs) {
    if (!st || rs >= P_D3D8_RS_MAX) return 0u;
    p_d3d8_state_t *ms = (p_d3d8_state_t *)st;
    bs_lock_lock(&ms->lock);
    uint32_t v = st->cur.rs[rs];
    bs_lock_unlock(&ms->lock);
    return v;
}
