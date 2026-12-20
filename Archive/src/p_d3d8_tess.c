/*
 * d3d8.patron/src/p_d3d8_tess.c
 * Pure-C23 Direct3D 8.1 Higher-Order Patch Tessellator (Rect, Tri, PN-Triangle N-Patches)
 * and CPU ProcessVertices Pipeline.
 *
 * ZERO mutable globals, ZERO raw libc heap/mem/OS primitives, ZERO powf(), ZERO C++.
 */
#include "p_d3d8_internal.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define D3D8_TESS_MAX_SEGS      64u
#define D3D8_TESS_NORMAL_STEP   1e-3f
#define D3D8_PATCH_INIT_CAP     16u

typedef struct d3d8_wset {
    uint32_t n;
    uint32_t idx[6];
    float    w[6];
} d3d8_wset_t;

typedef struct d3d8_axis {
    float       s;
    d3d8_wset_t w;
    d3d8_wset_t plus;
    d3d8_wset_t minus;
} d3d8_axis_t;

typedef struct d3d8_ctrl_pt {
    float r[P_D3D8_VTX_NUM_REGS][4];
} d3d8_ctrl_pt_t;

typedef struct d3d8_cached_patch {
    uint32_t            handle;
    uint8_t             alive;
    uint8_t             is_tri;
    uint16_t            _pad;
    uint32_t            width;
    uint32_t            height;
    uint32_t            basis;
    uint32_t            degree;
    float               segs[4];
    uint32_t            present;
    p_d3d8_vtx_layout_t layout;
    p_d3d8_tess_outs_t  outs;
    d3d8_ctrl_pt_t     *pts;
    uint32_t            pt_cnt;
} d3d8_cached_patch_t;

struct p_d3d8_tess {
    p_d3d8_dev_t        *dev;
    bs_lock_t            lock;
    d3d8_cached_patch_t *patches;
    uint32_t             patch_cap;
    float               *scratch_vtx;
    size_t               scratch_vtx_cap;
    uint32_t            *scratch_idx;
    size_t               scratch_idx_cap;
};

static const uint8_t kFmtBytes[8] = { 4u, 8u, 12u, 16u, 4u, 4u, 4u, 8u };
static const uint8_t kFmtComps[8] = { 1u, 2u, 3u, 4u, 4u, 4u, 2u, 4u };
static const float   kFact[6]     = { 1.0f, 1.0f, 2.0f, 6.0f, 24.0f, 120.0f };

/* ============================================================================
 * Basis Polynomials & Element Unpacking (No powf)
 * ============================================================================ */
static float int_pow(float x, uint32_t n) {
    float r = 1.0f;
    for (uint32_t i = 0u; i < n; i++) r *= x;
    return r;
}

static float binomial(uint32_t n, uint32_t k) {
    float r = 1.0f;
    for (uint32_t i = 1u; i <= k; i++) r = r * (float)(n - k + i) / (float)i;
    return r;
}

static float bspline_basis(int i, int d, float x) {
    if (d == 0) return (x >= (float)i && x < (float)(i + 1)) ? 1.0f : 0.0f;
    return (x - (float)i) / (float)d * bspline_basis(i, d - 1, x) +
           ((float)(i + d + 1) - x) / (float)d * bspline_basis(i + 1, d - 1, x);
}

static d3d8_wset_t weights_1d(uint32_t basis, uint32_t deg, uint32_t cnt, float s) {
    d3d8_wset_t o;
    (void)bs_mem_zero(nullptr, &o, sizeof(o));
    if (s < 0.0f) s = 0.0f;
    if (s > 1.0f) s = 1.0f;
    if (basis == 0u) { /* Bezier */
        for (uint32_t i = 0u; i <= deg; i++) {
            o.idx[o.n] = i;
            o.w[o.n++] = binomial(deg, i) * int_pow(s, i) * int_pow(1.0f - s, deg - i);
        }
        return o;
    }
    if (basis == 2u) { /* Interpolate (Catmull-Rom) */
        uint32_t spans = cnt - 1u;
        float    t     = s * (float)spans;
        uint32_t k     = ((uint32_t)t < spans) ? (uint32_t)t : (spans - 1u);
        float    f     = t - (float)k;
        float    f2    = f * f, f3 = f2 * f;
        float    w[4]  = {
            0.5f * (-f3 + 2.0f * f2 - f),
            0.5f * (3.0f * f3 - 5.0f * f2 + 2.0f),
            0.5f * (-3.0f * f3 + 4.0f * f2 + f),
            0.5f * (f3 - f2),
        };
        for (int m = 0; m < 4; m++) {
            int ix = (int)k - 1 + m;
            if (ix < 0) ix = 0;
            if (ix >= (int)cnt) ix = (int)cnt - 1;
            o.idx[o.n] = (uint32_t)ix;
            o.w[o.n++] = w[m];
        }
        return o;
    }
    /* B-spline */
    uint32_t spans = cnt - deg;
    float    t     = s * (float)spans;
    uint32_t k     = ((uint32_t)t < spans) ? (uint32_t)t : (spans - 1u);
    float    rem   = t - (float)k;
    if (rem > 1.0f - 1e-6f) rem = 1.0f - 1e-6f;
    float    x     = (float)deg + (float)k + rem;
    for (uint32_t i = k; i <= k + deg; i++) {
        o.idx[o.n] = i;
        o.w[o.n++] = bspline_basis((int)i, (int)deg, x);
    }
    return o;
}

static d3d8_axis_t make_axis(uint32_t basis, uint32_t deg, uint32_t cnt, float s, int normals) {
    d3d8_axis_t a;
    (void)bs_mem_zero(nullptr, &a, sizeof(a));
    a.s = s;
    a.w = weights_1d(basis, deg, cnt, s);
    if (normals) {
        float sp = s + D3D8_TESS_NORMAL_STEP;
        float sm = s - D3D8_TESS_NORMAL_STEP;
        a.plus  = weights_1d(basis, deg, cnt, sp > 1.0f ? 1.0f : sp);
        a.minus = weights_1d(basis, deg, cnt, sm < 0.0f ? 0.0f : sm);
    }
    return a;
}

static uint32_t clamp_segs(float seg, int continuous) {
    if (!(seg >= 1.0f)) return 1u;
    float n = continuous ? ceilf(seg) : floorf(seg);
    if (n > (float)D3D8_TESS_MAX_SEGS) n = (float)D3D8_TESS_MAX_SEGS;
    return (n >= 1.0f) ? (uint32_t)n : 1u;
}

static float snap_edge(float t, uint32_t own) {
    return roundf(t * (float)own) / (float)own;
}

static void cross3(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static void norm3(float v[3]) {
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 0.0f) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

static void read_vtx_elem(uint8_t fmt, const uint8_t *p, float out[4]) {
    out[0] = out[1] = out[2] = 0.0f;
    out[3] = 1.0f;
    if (fmt <= 3u) {
        for (uint32_t i = 0u; i <= fmt; i++) {
            (void)bs_mem_copy(nullptr, &out[i], 4u, p + i * 4u, 4u);
        }
    } else if (fmt == 4u) { /* D3DCOLOR BGRA */
        out[0] = (float)p[2] / 255.0f;
        out[1] = (float)p[1] / 255.0f;
        out[2] = (float)p[0] / 255.0f;
        out[3] = (float)p[3] / 255.0f;
    } else if (fmt == 5u) { /* UBYTE4 */
        for (uint32_t i = 0u; i < 4u; i++) out[i] = (float)p[i];
    } else { /* SHORT2 / SHORT4 */
        uint32_t n = (fmt == 6u) ? 2u : 4u;
        for (uint32_t i = 0u; i < n; i++) {
            int16_t v = 0;
            (void)bs_mem_copy(nullptr, &v, 2u, p + i * 2u, 2u);
            out[i] = (float)v;
        }
    }
}

static uint32_t tri_patch_vtx_cnt(uint32_t deg) {
    return (deg == 1u) ? 3u : ((deg == 3u) ? 10u : ((deg == 5u) ? 21u : 0u));
}

static int valid_rect_patch(uint32_t basis, uint32_t deg, uint32_t w, uint32_t h) {
    if (basis == 0u) return (deg == 1u || deg == 3u || deg == 5u) && w == deg + 1u && h == deg + 1u;
    if (basis == 1u) return (deg == 1u || deg == 3u || deg == 5u) && w > deg && h > deg;
    if (basis == 2u) return deg == 3u && w > deg && h > deg;
    return 0;
}

static int ensure_scratch(p_d3d8_tess_t *t, size_t floats_need, size_t idx_need) {
    bs_mem_t *hm = t->dev->ctx->host_mem;
    if (floats_need > t->scratch_vtx_cap) {
        float *nf = (float *)bs_mem_host_alloc(hm, floats_need * sizeof(float), 16u);
        if (!nf) return 0;
        bs_mem_host_free(hm, t->scratch_vtx);
        t->scratch_vtx     = nf;
        t->scratch_vtx_cap = floats_need;
    }
    if (idx_need > t->scratch_idx_cap) {
        uint32_t *ni = (uint32_t *)bs_mem_host_alloc(hm, idx_need * sizeof(uint32_t), 16u);
        if (!ni) return 0;
        bs_mem_host_free(hm, t->scratch_idx);
        t->scratch_idx     = ni;
        t->scratch_idx_cap = idx_need;
    }
    return 1;
}

static void build_float4_layout(uint32_t present, uint8_t pretransformed,
                                p_d3d8_vtx_layout_t *out, int slot_map[P_D3D8_VTX_NUM_REGS],
                                uint32_t regs[P_D3D8_VTX_NUM_REGS], uint32_t *out_cnt) {
    (void)bs_mem_zero(nullptr, out, sizeof(*out));
    uint32_t cnt = 0u;
    for (uint32_t r = 0u; r < P_D3D8_VTX_NUM_REGS; r++) {
        slot_map[r] = -1;
        if ((present >> r) & 1u) {
            slot_map[r]         = (int)cnt;
            regs[cnt]           = r;
            out->reg[r].present = 1u;
            out->reg[r].stream  = 0u;
            out->reg[r].fmt     = 3u; /* FLOAT4 */
            out->reg[r].offset  = (uint16_t)(cnt * 16u);
            cnt++;
        }
    }
    out->implied_stride[0] = cnt * 16u;
    out->stream_mask       = 1u;
    out->valid             = (cnt > 0u) ? 1u : 0u;
    out->pretransformed    = pretransformed;
    *out_cnt               = cnt;
}

/* ============================================================================
 * Lifecycle & Cached Patch Table
 * ============================================================================ */
p_d3d8_tess_t *p_d3d8_tess_create(p_d3d8_dev_t *dev) {
    if (!dev || !dev->ctx) return nullptr;
    bs_mem_t *hm = dev->ctx->host_mem;
    p_d3d8_tess_t *t = (p_d3d8_tess_t *)bs_mem_host_calloc(hm, 1u, sizeof(*t));
    if (!t) return nullptr;
    t->dev     = dev;
    t->lock    = (bs_lock_t)BS_LOCK_INIT;
    t->patches = (d3d8_cached_patch_t *)bs_mem_host_calloc(hm, D3D8_PATCH_INIT_CAP, sizeof(*t->patches));
    if (!t->patches) {
        bs_mem_host_free(hm, t);
        return nullptr;
    }
    t->patch_cap = D3D8_PATCH_INIT_CAP;
    return t;
}

void p_d3d8_tess_destroy(p_d3d8_tess_t *t) {
    if (!t || !t->dev || !t->dev->ctx) return;
    bs_mem_t *hm = t->dev->ctx->host_mem;
    for (uint32_t i = 0u; i < t->patch_cap; i++) {
        if (t->patches[i].pts) bs_mem_host_free(hm, t->patches[i].pts);
    }
    bs_mem_host_free(hm, t->patches);
    bs_mem_host_free(hm, t->scratch_vtx);
    bs_mem_host_free(hm, t->scratch_idx);
    bs_mem_host_free(hm, t);
}

static d3d8_cached_patch_t *patch_find_locked(p_d3d8_tess_t *t, uint32_t handle, int create) {
    d3d8_cached_patch_t *free_slot = nullptr;
    for (uint32_t i = 0u; i < t->patch_cap; i++) {
        if (t->patches[i].alive && t->patches[i].handle == handle) return &t->patches[i];
        if (!t->patches[i].alive && !free_slot) free_slot = &t->patches[i];
    }
    if (!create) return nullptr;
    if (!free_slot) {
        bs_mem_t *hm   = t->dev->ctx->host_mem;
        uint32_t  ncap = t->patch_cap * 2u;
        d3d8_cached_patch_t *np = (d3d8_cached_patch_t *)bs_mem_host_calloc(hm, ncap, sizeof(*np));
        if (!np) return nullptr;
        (void)bs_mem_copy(hm, np, (size_t)ncap * sizeof(*np), t->patches, (size_t)t->patch_cap * sizeof(*np));
        bs_mem_host_free(hm, t->patches);
        free_slot    = &np[t->patch_cap];
        t->patches   = np;
        t->patch_cap = ncap;
    }
    return free_slot;
}

void p_d3d8_svc_delete_patch(p_d3d8_dev_t *dev, uint32_t handle) {
    if (!dev || !dev->tess || handle == 0u) return;
    p_d3d8_tess_t *t  = dev->tess;
    bs_mem_t      *hm = dev->ctx->host_mem;
    bs_lock_lock(&t->lock);
    d3d8_cached_patch_t *p = patch_find_locked(t, handle, 0);
    if (p) {
        bs_mem_host_free(hm, p->pts);
        (void)bs_mem_zero(hm, p, sizeof(*p));
    }
    bs_lock_unlock(&t->lock);
}

static int read_ctrl_pts_from_vbs(p_d3d8_dev_t *dev, const p_d3d8_packed_draw_t *pd,
                                  const uint32_t *indices, uint32_t cnt,
                                  d3d8_ctrl_pt_t *pts, uint32_t *out_present) {
    bs_mem_t *hm = dev->ctx->host_mem;
    (void)bs_mem_zero(hm, pts, (size_t)cnt * sizeof(*pts));
    uint32_t present = 0u;

    for (uint32_t s = 0u; s < P_D3D8_MAX_STREAMS; s++) {
        int used = 0;
        for (uint32_t r = 0u; r < P_D3D8_VTX_NUM_REGS; r++) {
            used |= (pd->layout.reg[r].present && pd->layout.reg[r].stream == s);
        }
        if (!used) continue;
        uint32_t vb_h   = pd->stream_vbs[s];
        uint32_t stride = pd->stream_strides[s];
        if (!vb_h || !stride) return P_D3D8_ERR_INVALID;
        p_d3d8_buf_desc_t bd;
        uint8_t *shadow = nullptr;
        if (!p_d3d8_res_get_buf_info(dev->res, vb_h, &bd, &shadow)) return P_D3D8_ERR_INVALID;

        uint8_t *tmp = nullptr;
        const uint8_t *data = shadow;
        if (!data) {
            tmp = (uint8_t *)bs_mem_host_alloc(hm, bd.byte_size, 16u);
            if (!tmp) return P_D3D8_ERR_NOMEM;
            if (p_d3d8_svc_buf_readback(dev, vb_h, 0u, tmp, bd.byte_size) != P_D3D8_OK) {
                bs_mem_host_free(hm, tmp);
                return P_D3D8_ERR_GPU;
            }
            data = tmp;
        }
        for (uint32_t r = 0u; r < P_D3D8_VTX_NUM_REGS; r++) {
            const p_d3d8_vtx_elem_t *e = &pd->layout.reg[r];
            if (!e->present || e->stream != s) continue;
            present |= 1u << r;
            uint32_t sz = kFmtBytes[e->fmt & 7u];
            for (uint32_t k = 0u; k < cnt; k++) {
                uint64_t at = (uint64_t)indices[k] * stride + e->offset;
                if (at + sz > bd.byte_size) {
                    if (tmp) bs_mem_host_free(hm, tmp);
                    return P_D3D8_ERR_INVALID;
                }
                read_vtx_elem(e->fmt, data + at, pts[k].r[r]);
            }
        }
        if (tmp) bs_mem_host_free(hm, tmp);
    }
    *out_present = present;
    return P_D3D8_OK;
}

/* ============================================================================
 * Rect Patch Evaluation
 * ============================================================================ */
static void rect_eval_reg(const d3d8_ctrl_pt_t *grid, uint32_t w, const d3d8_wset_t *wu,
                          const d3d8_wset_t *wv, uint32_t reg, float dst[4]) {
    float acc[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    for (uint32_t b = 0u; b < wv->n; b++) {
        const d3d8_ctrl_pt_t *row = grid + (size_t)wv->idx[b] * w;
        for (uint32_t a = 0u; a < wu->n; a++) {
            float wt = wu->w[a] * wv->w[b];
            const float *src = row[wu->idx[a]].r[reg];
            for (int k = 0; k < 4; k++) acc[k] += wt * src[k];
        }
    }
    for (int k = 0; k < 4; k++) dst[k] = acc[k];
}

static int run_rect_tess_locked(p_d3d8_tess_t *t, const d3d8_cached_patch_t *p, int continuous,
                                p_d3d8_tess_mesh_t *out) {
    bs_mem_t *hm = t->dev->ctx->host_mem;
    uint32_t s[4];
    for (int i = 0; i < 4; i++) s[i] = clamp_segs(p->segs[i], continuous);
    uint32_t nu = (s[0] > s[2]) ? s[0] : s[2];
    uint32_t nv = (s[1] > s[3]) ? s[1] : s[3];
    int do_nrm  = (p->outs.normal_in >= 0 && p->outs.normal_in < (int32_t)P_D3D8_VTX_NUM_REGS &&
                   p->outs.normal_out >= 0 && p->outs.normal_out < (int32_t)P_D3D8_VTX_NUM_REGS);
    int do_uv   = (p->outs.uv_reg >= 0 && p->outs.uv_reg < (int32_t)P_D3D8_VTX_NUM_REGS);

    uint32_t out_mask = p->present;
    if (do_nrm) out_mask |= 1u << (uint32_t)p->outs.normal_out;
    if (do_uv)  out_mask |= 1u << (uint32_t)p->outs.uv_reg;

    int      in_smap[P_D3D8_VTX_NUM_REGS], out_smap[P_D3D8_VTX_NUM_REGS];
    uint32_t in_regs[P_D3D8_VTX_NUM_REGS], out_regs[P_D3D8_VTX_NUM_REGS];
    uint32_t in_cnt = 0u, out_cnt = 0u;
    p_d3d8_vtx_layout_t dummy_l;
    build_float4_layout(p->present, p->layout.pretransformed, &dummy_l, in_smap, in_regs, &in_cnt);
    build_float4_layout(out_mask, p->layout.pretransformed, &out->layout, out_smap, out_regs, &out_cnt);

    uint32_t vtx_cnt = (nu + 1u) * (nv + 1u);
    uint32_t idx_cnt = nu * nv * 6u;
    if (!ensure_scratch(t, (size_t)vtx_cnt * out_cnt * 4u, idx_cnt)) return P_D3D8_ERR_NOMEM;

    size_t ax_cnt = (size_t)(nu + 1u) * 3u + (size_t)(nv + 1u) * 3u;
    d3d8_axis_t *axes = (d3d8_axis_t *)bs_mem_host_alloc(hm, ax_cnt * sizeof(*axes), 16u);
    if (!axes) return P_D3D8_ERR_NOMEM;
    d3d8_axis_t *u_top = axes, *u_bot = u_top + (nu + 1u), *u_in = u_bot + (nu + 1u);
    d3d8_axis_t *v_lft = u_in + (nu + 1u), *v_rgt = v_lft + (nv + 1u), *v_in = v_rgt + (nv + 1u);

    for (uint32_t c = 0u; c <= nu; c++) {
        float u = (float)c / (float)nu;
        u_top[c] = make_axis(p->basis, p->degree, p->width, snap_edge(u, s[0]), do_nrm);
        u_bot[c] = make_axis(p->basis, p->degree, p->width, snap_edge(u, s[2]), do_nrm);
        u_in[c]  = make_axis(p->basis, p->degree, p->width, u, do_nrm);
    }
    for (uint32_t r = 0u; r <= nv; r++) {
        float v = (float)r / (float)nv;
        v_lft[r] = make_axis(p->basis, p->degree, p->height, snap_edge(v, s[3]), do_nrm);
        v_rgt[r] = make_axis(p->basis, p->degree, p->height, snap_edge(v, s[1]), do_nrm);
        v_in[r]  = make_axis(p->basis, p->degree, p->height, v, do_nrm);
    }

    float *dst = t->scratch_vtx;
    uint32_t flts = out_cnt * 4u;
    for (uint32_t r = 0u; r <= nv; r++) {
        for (uint32_t c = 0u; c <= nu; c++, dst += flts) {
            const d3d8_axis_t *ua = (r == 0u) ? &u_top[c] : ((r == nv) ? &u_bot[c] : &u_in[c]);
            const d3d8_axis_t *va = (c == nu) ? &v_rgt[r] : ((c == 0u) ? &v_lft[r] : &v_in[r]);
            for (uint32_t k = 0u; k < in_cnt; k++) {
                uint32_t reg = in_regs[k];
                rect_eval_reg(p->pts, p->width, &ua->w, &va->w, reg, dst + (size_t)out_smap[reg] * 4u);
            }
            if (do_nrm) {
                float a[4], b[4], c2[4], d[4], du[3], dv[3], n[3];
                uint32_t nreg = (uint32_t)p->outs.normal_in;
                rect_eval_reg(p->pts, p->width, &ua->plus, &va->w, nreg, a);
                rect_eval_reg(p->pts, p->width, &ua->minus, &va->w, nreg, b);
                rect_eval_reg(p->pts, p->width, &ua->w, &va->plus, nreg, c2);
                rect_eval_reg(p->pts, p->width, &ua->w, &va->minus, nreg, d);
                for (int k = 0; k < 3; k++) { du[k] = a[k] - b[k]; dv[k] = c2[k] - d[k]; }
                cross3(du, dv, n);
                norm3(n);
                float *nd = dst + (size_t)out_smap[p->outs.normal_out] * 4u;
                nd[0] = n[0]; nd[1] = n[1]; nd[2] = n[2]; nd[3] = 1.0f;
            }
            if (do_uv) {
                float *ud = dst + (size_t)out_smap[p->outs.uv_reg] * 4u;
                ud[0] = ua->s; ud[1] = va->s; ud[2] = 0.0f; ud[3] = 1.0f;
            }
        }
    }
    bs_mem_host_free(hm, axes);

    uint32_t *idx = t->scratch_idx;
    for (uint32_t r = 0u; r < nv; r++) {
        for (uint32_t c = 0u; c < nu; c++) {
            uint32_t a = r * (nu + 1u) + c, b = a + 1u, d = a + nu + 1u, e = d + 1u;
            *idx++ = a; *idx++ = b; *idx++ = d;
            *idx++ = b; *idx++ = e; *idx++ = d;
        }
    }
    out->vtx_data  = t->scratch_vtx;
    out->idx_data  = t->scratch_idx;
    out->vtx_count = vtx_cnt;
    out->idx_count = idx_cnt;
    out->stride    = out->layout.implied_stride[0];
    out->present   = out_mask;
    return P_D3D8_OK;
}

int p_d3d8_tess_eval_rect(p_d3d8_dev_t *dev, uint32_t handle, const float num_segs[4],
                          const p_d3d8_rectpatch_info_t *info, p_d3d8_tess_mesh_t *out) {
    if (!dev || !dev->tess || !out || (handle == 0u && !info)) return P_D3D8_ERR_INVALID;
    p_d3d8_tess_t *t    = dev->tess;
    bs_mem_t      *hm   = dev->ctx->host_mem;
    int            cont = (p_d3d8_state_get_rs_raw(dev->state, 163u) == 1u);

    if (!info) {
        bs_lock_lock(&t->lock);
        d3d8_cached_patch_t *cp = patch_find_locked(t, handle, 0);
        if (!cp || cp->is_tri) { bs_lock_unlock(&t->lock); return P_D3D8_ERR_INVALID; }
        if (num_segs) (void)bs_mem_copy(hm, cp->segs, 16u, num_segs, 16u);
        int rc = run_rect_tess_locked(t, cp, cont, out);
        bs_lock_unlock(&t->lock);
        return rc;
    }
    if (!num_segs || info->basis > 2u ||
        !valid_rect_patch(info->basis, info->order, info->width, info->height) ||
        info->start_vertex_offset_width + info->width > info->stride) {
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_packed_draw_t pd;
    if (p_d3d8_state_pack_draw(dev, P_D3D8_PT_TRIANGLELIST, 0u, &pd) != P_D3D8_OK) return P_D3D8_ERR_INVALID;

    uint32_t pt_cnt = info->width * info->height;
    uint32_t *idx   = (uint32_t *)bs_mem_host_alloc(hm, (size_t)pt_cnt * sizeof(uint32_t), 16u);
    d3d8_ctrl_pt_t *pts = (d3d8_ctrl_pt_t *)bs_mem_host_alloc(hm, (size_t)pt_cnt * sizeof(*pts), 16u);
    if (!idx || !pts) {
        bs_mem_host_free(hm, idx);
        bs_mem_host_free(hm, pts);
        return P_D3D8_ERR_NOMEM;
    }
    uint32_t k = 0u;
    for (uint32_t j = 0u; j < info->height; j++) {
        for (uint32_t i = 0u; i < info->width; i++) {
            idx[k++] = (info->start_vertex_offset_height + j) * info->stride +
                       info->start_vertex_offset_width + i;
        }
    }
    uint32_t present = 0u;
    int rc = read_ctrl_pts_from_vbs(dev, &pd, idx, pt_cnt, pts, &present);
    bs_mem_host_free(hm, idx);
    if (rc != P_D3D8_OK) { bs_mem_host_free(hm, pts); return rc; }

    d3d8_cached_patch_t patch;
    (void)bs_mem_zero(hm, &patch, sizeof(patch));
    patch.handle  = handle;
    patch.alive   = 1u;
    patch.width   = info->width;
    patch.height  = info->height;
    patch.basis   = info->basis;
    patch.degree  = info->order;
    patch.present = present;
    patch.layout  = pd.layout;
    patch.pts     = pts;
    patch.pt_cnt  = pt_cnt;
    patch.outs.normal_in = patch.outs.normal_out = patch.outs.uv_reg = -1;
    if (pd.vs_handle) (void)p_d3d8_shader_get_vs_tess(dev->shaders, pd.vs_handle, &patch.outs);
    (void)bs_mem_copy(hm, patch.segs, 16u, num_segs, 16u);

    bs_lock_lock(&t->lock);
    if (handle != 0u) {
        d3d8_cached_patch_t *slot = patch_find_locked(t, handle, 1);
        if (!slot) { bs_lock_unlock(&t->lock); bs_mem_host_free(hm, pts); return P_D3D8_ERR_NOMEM; }
        if (slot->pts) bs_mem_host_free(hm, slot->pts);
        *slot = patch;
        rc    = run_rect_tess_locked(t, slot, cont, out);
    } else {
        rc = run_rect_tess_locked(t, &patch, cont, out);
        bs_mem_host_free(hm, pts);
    }
    bs_lock_unlock(&t->lock);
    return rc;
}

/* ============================================================================
 * Tri Patch Evaluation (Bézier Degrees 1, 3, 5)
 * ============================================================================ */
static uint32_t tri_idx(uint32_t b, uint32_t c) {
    uint32_t r = b + c;
    return r * (r + 1u) / 2u + c;
}

static int run_tri_tess_locked(p_d3d8_tess_t *t, const d3d8_cached_patch_t *p, int continuous,
                               p_d3d8_tess_mesh_t *out) {
    uint32_t s[3];
    uint32_t n = 1u;
    for (int i = 0; i < 3; i++) {
        s[i] = clamp_segs(p->segs[i], continuous);
        if (s[i] > n) n = s[i];
    }
    int do_nrm = (p->outs.normal_in >= 0 && p->outs.normal_in < (int32_t)P_D3D8_VTX_NUM_REGS &&
                  p->outs.normal_out >= 0 && p->outs.normal_out < (int32_t)P_D3D8_VTX_NUM_REGS);
    int do_uv  = (p->outs.uv_reg >= 0 && p->outs.uv_reg < (int32_t)P_D3D8_VTX_NUM_REGS);

    uint32_t out_mask = p->present;
    if (do_nrm) out_mask |= 1u << (uint32_t)p->outs.normal_out;
    if (do_uv)  out_mask |= 1u << (uint32_t)p->outs.uv_reg;

    int      in_smap[P_D3D8_VTX_NUM_REGS], out_smap[P_D3D8_VTX_NUM_REGS];
    uint32_t in_regs[P_D3D8_VTX_NUM_REGS], out_regs[P_D3D8_VTX_NUM_REGS];
    uint32_t in_cnt = 0u, out_cnt = 0u;
    p_d3d8_vtx_layout_t dummy_l;
    build_float4_layout(p->present, p->layout.pretransformed, &dummy_l, in_smap, in_regs, &in_cnt);
    build_float4_layout(out_mask, p->layout.pretransformed, &out->layout, out_smap, out_regs, &out_cnt);

    uint32_t vtx_cnt = (n + 1u) * (n + 2u) / 2u;
    uint32_t idx_cnt = n * n * 3u;
    if (!ensure_scratch(t, (size_t)vtx_cnt * out_cnt * 4u, idx_cnt)) return P_D3D8_ERR_NOMEM;

    float *dst = t->scratch_vtx;
    uint32_t flts = out_cnt * 4u;
    uint32_t deg  = p->degree;

    for (uint32_t i = 0u; i <= n; i++) {
        for (uint32_t j = 0u; j <= i; j++, dst += flts) {
            float apex = 1.0f - (float)i / (float)n, right = (float)j / (float)n, left = (float)(i - j) / (float)n;
            if (j == i && i > 0u && i < n) {
                float u = snap_edge((float)i / (float)n, s[0]);
                apex = 1.0f - u; right = u; left = 0.0f;
            } else if (i == n && j > 0u && j < n) {
                float u = snap_edge((float)(n - j) / (float)n, s[1]);
                right = 1.0f - u; left = u; apex = 0.0f;
            } else if (j == 0u && i > 0u && i < n) {
                float u = snap_edge((float)(n - i) / (float)n, s[2]);
                left = 1.0f - u; apex = u; right = 0.0f;
            }
            float pa[6] = { 1.0f }, pl[6] = { 1.0f }, pr[6] = { 1.0f };
            for (int k = 1; k < 6; k++) {
                pa[k] = pa[k - 1] * apex;
                pl[k] = pl[k - 1] * left;
                pr[k] = pr[k - 1] * right;
            }
            for (uint32_t k = 0u; k < in_cnt; k++) {
                (void)bs_mem_zero(nullptr, dst + (size_t)out_smap[in_regs[k]] * 4u, 16u);
            }
            for (uint32_t r = 0u; r <= deg; r++) {
                for (uint32_t k = 0u; k <= r; k++) {
                    uint32_t a = deg - r, b = r - k, c = k;
                    float wt = kFact[deg] / (kFact[a] * kFact[b] * kFact[c]) * pa[a] * pl[b] * pr[c];
                    const d3d8_ctrl_pt_t *cp = &p->pts[r * (r + 1u) / 2u + k];
                    for (uint32_t q = 0u; q < in_cnt; q++) {
                        uint32_t reg = in_regs[q];
                        float   *od  = dst + (size_t)out_smap[reg] * 4u;
                        for (int m = 0; m < 4; m++) od[m] += wt * cp->r[reg][m];
                    }
                }
            }
            if (do_nrm) {
                uint32_t reg = (uint32_t)p->outs.normal_in, m = deg - 1u;
                float dr[3] = { 0 }, dl[3] = { 0 }, nv3[3];
                for (uint32_t r = 0u; r <= m; r++) {
                    for (uint32_t k = 0u; k <= r; k++) {
                        uint32_t a = m - r, b = r - k, c = k;
                        float wt = (float)deg * kFact[m] / (kFact[a] * kFact[b] * kFact[c]) * pa[a] * pl[b] * pr[c];
                        const d3d8_ctrl_pt_t *base = &p->pts[tri_idx(b, c)];
                        const d3d8_ctrl_pt_t *tor  = &p->pts[tri_idx(b, c + 1u)];
                        const d3d8_ctrl_pt_t *tol  = &p->pts[tri_idx(b + 1u, c)];
                        for (int q = 0; q < 3; q++) {
                            dr[q] += wt * (tor->r[reg][q] - base->r[reg][q]);
                            dl[q] += wt * (tol->r[reg][q] - base->r[reg][q]);
                        }
                    }
                }
                cross3(dr, dl, nv3);
                norm3(nv3);
                float *nd = dst + (size_t)out_smap[p->outs.normal_out] * 4u;
                nd[0] = nv3[0]; nd[1] = nv3[1]; nd[2] = nv3[2]; nd[3] = 1.0f;
            }
            if (do_uv) {
                float *ud = dst + (size_t)out_smap[p->outs.uv_reg] * 4u;
                ud[0] = right; ud[1] = left; ud[2] = 0.0f; ud[3] = 1.0f;
            }
        }
    }

    uint32_t *idx = t->scratch_idx;
    for (uint32_t i = 0u; i < n; i++) {
        for (uint32_t j = 0u; j <= i; j++) {
            uint32_t v0 = i * (i + 1u) / 2u + j;
            uint32_t v1 = (i + 1u) * (i + 2u) / 2u + j + 1u;
            uint32_t v2 = (i + 1u) * (i + 2u) / 2u + j;
            *idx++ = v0; *idx++ = v1; *idx++ = v2;
            if (j < i) {
                *idx++ = v0; *idx++ = v0 + 1u; *idx++ = v1;
            }
        }
    }
    out->vtx_data  = t->scratch_vtx;
    out->idx_data  = t->scratch_idx;
    out->vtx_count = vtx_cnt;
    out->idx_count = idx_cnt;
    out->stride    = out->layout.implied_stride[0];
    out->present   = out_mask;
    return P_D3D8_OK;
}

int p_d3d8_tess_eval_tri(p_d3d8_dev_t *dev, uint32_t handle, const float num_segs[3],
                         const p_d3d8_tripatch_info_t *info, p_d3d8_tess_mesh_t *out) {
    if (!dev || !dev->tess || !out || (handle == 0u && !info)) return P_D3D8_ERR_INVALID;
    p_d3d8_tess_t *t    = dev->tess;
    bs_mem_t      *hm   = dev->ctx->host_mem;
    int            cont = (p_d3d8_state_get_rs_raw(dev->state, 163u) == 1u);

    if (!info) {
        bs_lock_lock(&t->lock);
        d3d8_cached_patch_t *cp = patch_find_locked(t, handle, 0);
        if (!cp || !cp->is_tri) { bs_lock_unlock(&t->lock); return P_D3D8_ERR_INVALID; }
        if (num_segs) (void)bs_mem_copy(hm, cp->segs, 12u, num_segs, 12u);
        int rc = run_tri_tess_locked(t, cp, cont, out);
        bs_lock_unlock(&t->lock);
        return rc;
    }
    if (!num_segs || info->basis != 0u || tri_patch_vtx_cnt(info->order) == 0u ||
        info->num_vertices != tri_patch_vtx_cnt(info->order)) {
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_packed_draw_t pd;
    if (p_d3d8_state_pack_draw(dev, P_D3D8_PT_TRIANGLELIST, 0u, &pd) != P_D3D8_OK) return P_D3D8_ERR_INVALID;

    uint32_t pt_cnt = info->num_vertices;
    uint32_t idx[21];
    for (uint32_t k = 0u; k < pt_cnt; k++) idx[k] = info->start_vertex_offset + k;
    d3d8_ctrl_pt_t *pts = (d3d8_ctrl_pt_t *)bs_mem_host_alloc(hm, (size_t)pt_cnt * sizeof(*pts), 16u);
    if (!pts) return P_D3D8_ERR_NOMEM;
    uint32_t present = 0u;
    int rc = read_ctrl_pts_from_vbs(dev, &pd, idx, pt_cnt, pts, &present);
    if (rc != P_D3D8_OK) { bs_mem_host_free(hm, pts); return rc; }

    d3d8_cached_patch_t patch;
    (void)bs_mem_zero(hm, &patch, sizeof(patch));
    patch.handle  = handle;
    patch.alive   = 1u;
    patch.is_tri  = 1u;
    patch.degree  = info->order;
    patch.present = present;
    patch.layout  = pd.layout;
    patch.pts     = pts;
    patch.pt_cnt  = pt_cnt;
    patch.outs.normal_in = patch.outs.normal_out = patch.outs.uv_reg = -1;
    if (pd.vs_handle) (void)p_d3d8_shader_get_vs_tess(dev->shaders, pd.vs_handle, &patch.outs);
    (void)bs_mem_copy(hm, patch.segs, 12u, num_segs, 12u);

    bs_lock_lock(&t->lock);
    if (handle != 0u) {
        d3d8_cached_patch_t *slot = patch_find_locked(t, handle, 1);
        if (!slot) { bs_lock_unlock(&t->lock); bs_mem_host_free(hm, pts); return P_D3D8_ERR_NOMEM; }
        if (slot->pts) bs_mem_host_free(hm, slot->pts);
        *slot = patch;
        rc    = run_tri_tess_locked(t, slot, cont, out);
    } else {
        rc = run_tri_tess_locked(t, &patch, cont, out);
        bs_mem_host_free(hm, pts);
    }
    bs_lock_unlock(&t->lock);
    return rc;
}

/* ============================================================================
 * Vlachos PN-Triangle N-Patch Tessellation
 * ============================================================================ */
static void pn_edge_pt(const float pi[3], const float pj[3], const float ni[3], float out[3]) {
    float d = (pj[0] - pi[0]) * ni[0] + (pj[1] - pi[1]) * ni[1] + (pj[2] - pi[2]) * ni[2];
    for (int k = 0; k < 3; k++) out[k] = (2.0f * pi[k] + pj[k] - d * ni[k]) / 3.0f;
}

static void pn_mid_nrm(const float pi[3], const float pj[3], const float ni[3], const float nj[3], float out[3]) {
    float dx = pj[0] - pi[0], dy = pj[1] - pi[1], dz = pj[2] - pi[2];
    float len2 = dx * dx + dy * dy + dz * dz;
    float s[3] = { ni[0] + nj[0], ni[1] + nj[1], ni[2] + nj[2] };
    float k = (len2 > 0.0f) ? (2.0f * (dx * s[0] + dy * s[1] + dz * s[2]) / len2) : 0.0f;
    out[0] = s[0] - k * dx; out[1] = s[1] - k * dy; out[2] = s[2] - k * dz;
    norm3(out);
}

int p_d3d8_tess_eval_npatch(p_d3d8_dev_t *dev, uint32_t prim_type,
                            const uint32_t *seq, uint32_t seq_cnt,
                            const void *up_data, uint32_t up_stride,
                            p_d3d8_tess_mesh_t *out) {
    if (!dev || !dev->tess || !seq || !out || seq_cnt < 3u) return P_D3D8_ERR_INVALID;
    p_d3d8_tess_t *t  = dev->tess;
    bs_mem_t      *hm = dev->ctx->host_mem;
    p_d3d8_packed_draw_t pd;
    if (p_d3d8_state_pack_draw(dev, prim_type, up_stride, &pd) != P_D3D8_OK) return P_D3D8_ERR_INVALID;

    uint32_t tri_cnt = (prim_type == P_D3D8_PT_TRIANGLELIST) ? (seq_cnt / 3u) : (seq_cnt - 2u);
    if (tri_cnt == 0u) return P_D3D8_ERR_INVALID;

    uint32_t *tris = (uint32_t *)bs_mem_host_alloc(hm, (size_t)tri_cnt * 3u * sizeof(uint32_t), 16u);
    d3d8_ctrl_pt_t *pts = (d3d8_ctrl_pt_t *)bs_mem_host_alloc(hm, (size_t)tri_cnt * 3u * sizeof(*pts), 16u);
    if (!tris || !pts) { bs_mem_host_free(hm, tris); bs_mem_host_free(hm, pts); return P_D3D8_ERR_NOMEM; }

    for (uint32_t i = 0u; i < tri_cnt; i++) {
        if (prim_type == P_D3D8_PT_TRIANGLELIST) {
            tris[i * 3u + 0u] = seq[i * 3u + 0u];
            tris[i * 3u + 1u] = seq[i * 3u + 1u];
            tris[i * 3u + 2u] = seq[i * 3u + 2u];
        } else if (prim_type == P_D3D8_PT_TRIANGLESTRIP) {
            tris[i * 3u + 0u] = (i & 1u) ? seq[i + 1u] : seq[i];
            tris[i * 3u + 1u] = (i & 1u) ? seq[i] : seq[i + 1u];
            tris[i * 3u + 2u] = seq[i + 2u];
        } else {
            tris[i * 3u + 0u] = seq[0u];
            tris[i * 3u + 1u] = seq[i + 1u];
            tris[i * 3u + 2u] = seq[i + 2u];
        }
    }

    uint32_t present = 0u;
    int rc = P_D3D8_OK;
    if (up_data) {
        (void)bs_mem_zero(hm, pts, (size_t)tri_cnt * 3u * sizeof(*pts));
        for (uint32_t r = 0u; r < P_D3D8_VTX_NUM_REGS; r++) {
            const p_d3d8_vtx_elem_t *e = &pd.layout.reg[r];
            if (!e->present || e->stream != 0u) continue;
            present |= 1u << r;
            for (uint32_t k = 0u; k < tri_cnt * 3u; k++) {
                read_vtx_elem(e->fmt, (const uint8_t *)up_data + (size_t)tris[k] * up_stride + e->offset, pts[k].r[r]);
            }
        }
    } else {
        rc = read_ctrl_pts_from_vbs(dev, &pd, tris, tri_cnt * 3u, pts, &present);
    }
    bs_mem_host_free(hm, tris);
    if (rc != P_D3D8_OK) { bs_mem_host_free(hm, pts); return rc; }

    uint32_t seg_bits = p_d3d8_state_get_rs_raw(dev->state, 164u);
    union { uint32_t u; float f; } seg_u = { .u = seg_bits };
    int      cont   = (p_d3d8_state_get_rs_raw(dev->state, 163u) == 1u);
    uint32_t n      = clamp_segs(seg_u.f, cont);
    int      cubic  = (p_d3d8_state_get_rs_raw(dev->state, 172u) != 1u);
    int      q_nrm  = (p_d3d8_state_get_rs_raw(dev->state, 173u) == 2u);

    int      smap[P_D3D8_VTX_NUM_REGS];
    uint32_t regs[P_D3D8_VTX_NUM_REGS], rcnt = 0u;
    build_float4_layout(present, 0u, &out->layout, smap, regs, &rcnt);
    uint32_t vpt = (n + 1u) * (n + 2u) / 2u;
    uint32_t ipt = n * n * 3u;

    bs_lock_lock(&t->lock);
    if (!ensure_scratch(t, (size_t)tri_cnt * vpt * rcnt * 4u, (size_t)tri_cnt * ipt)) {
        bs_lock_unlock(&t->lock);
        bs_mem_host_free(hm, pts);
        return P_D3D8_ERR_NOMEM;
    }

    float    *dst  = t->scratch_vtx;
    uint32_t *idst = t->scratch_idx;
    uint32_t  flts = rcnt * 4u;
    int has_nrm    = (smap[3] >= 0);

    for (uint32_t ti = 0u; ti < tri_cnt; ti++) {
        const d3d8_ctrl_pt_t *a = &pts[ti * 3u + 0u];
        const d3d8_ctrl_pt_t *b = &pts[ti * 3u + 1u];
        const d3d8_ctrl_pt_t *c = &pts[ti * 3u + 2u];
        const float *p1 = a->r[0], *p2 = b->r[0], *p3 = c->r[0];
        float z3[3] = { 0.0f, 0.0f, 0.0f };
        const float *n1 = has_nrm ? a->r[3] : z3, *n2 = has_nrm ? b->r[3] : z3, *n3 = has_nrm ? c->r[3] : z3;
        float b210[3], b120[3], b021[3], b012[3], b102[3], b201[3], b111[3];
        pn_edge_pt(p1, p2, n1, b210); pn_edge_pt(p2, p1, n2, b120);
        pn_edge_pt(p2, p3, n2, b021); pn_edge_pt(p3, p2, n3, b012);
        pn_edge_pt(p3, p1, n3, b102); pn_edge_pt(p1, p3, n1, b201);
        for (int k = 0; k < 3; k++) {
            float e = (b210[k] + b120[k] + b021[k] + b012[k] + b102[k] + b201[k]) / 6.0f;
            float v = (p1[k] + p2[k] + p3[k]) / 3.0f;
            b111[k] = e + 0.5f * (e - v);
        }
        float n110[3], n011[3], n101[3];
        if (has_nrm && q_nrm) {
            pn_mid_nrm(p1, p2, n1, n2, n110);
            pn_mid_nrm(p2, p3, n2, n3, n011);
            pn_mid_nrm(p3, p1, n3, n1, n101);
        }

        uint32_t base = ti * vpt;
        for (uint32_t i = 0u; i <= n; i++) {
            for (uint32_t j = 0u; j <= i; j++, dst += flts) {
                float w = 1.0f - (float)i / (float)n, u = (float)j / (float)n, s = (float)(i - j) / (float)n;
                for (uint32_t q = 0u; q < rcnt; q++) {
                    uint32_t reg = regs[q];
                    for (int m = 0; m < 4; m++) {
                        dst[q * 4u + (uint32_t)m] = w * a->r[reg][m] + u * b->r[reg][m] + s * c->r[reg][m];
                    }
                }
                if (cubic && smap[0] >= 0) {
                    float *pdst = dst + (size_t)smap[0] * 4u;
                    for (int k = 0; k < 3; k++) {
                        pdst[k] = w * w * w * p1[k] + u * u * u * p2[k] + s * s * s * p3[k] +
                                  3.0f * w * w * u * b210[k] + 3.0f * w * u * u * b120[k] +
                                  3.0f * u * u * s * b021[k] + 3.0f * u * s * s * b012[k] +
                                  3.0f * w * s * s * b102[k] + 3.0f * w * w * s * b201[k] +
                                  6.0f * w * u * s * b111[k];
                    }
                }
                if (has_nrm && q_nrm) {
                    float nm[3];
                    for (int k = 0; k < 3; k++) {
                        nm[k] = w * w * n1[k] + u * u * n2[k] + s * s * n3[k] +
                                w * u * n110[k] + u * s * n011[k] + w * s * n101[k];
                    }
                    norm3(nm);
                    float *nd = dst + (size_t)smap[3] * 4u;
                    nd[0] = nm[0]; nd[1] = nm[1]; nd[2] = nm[2];
                }
            }
        }
        for (uint32_t i = 0u; i < n; i++) {
            for (uint32_t j = 0u; j <= i; j++) {
                uint32_t v0 = base + i * (i + 1u) / 2u + j;
                uint32_t v1 = base + (i + 1u) * (i + 2u) / 2u + j + 1u;
                uint32_t v2 = base + (i + 1u) * (i + 2u) / 2u + j;
                *idst++ = v0; *idst++ = v1; *idst++ = v2;
                if (j < i) { *idst++ = v0; *idst++ = v0 + 1u; *idst++ = v1; }
            }
        }
    }
    out->vtx_data  = t->scratch_vtx;
    out->idx_data  = t->scratch_idx;
    out->vtx_count = tri_cnt * vpt;
    out->idx_count = tri_cnt * ipt;
    out->stride    = out->layout.implied_stride[0];
    out->present   = present;
    bs_lock_unlock(&t->lock);
    bs_mem_host_free(hm, pts);
    return P_D3D8_OK;
}

/* ============================================================================
 * CPU ProcessVertices (Transform -> XYZRHW + Clip Status Update)
 * ============================================================================ */
static uint32_t frustum_clip_code(float x, float y, float z, float w) {
    uint32_t c = 0u;
    if (x < -w)   c |= 0x001u;
    if (x > w)    c |= 0x002u;
    if (y > w)    c |= 0x004u;
    if (y < -w)   c |= 0x008u;
    if (z < 0.0f) c |= 0x010u;
    if (z > w)    c |= 0x020u;
    return c;
}

int p_d3d8_svc_process_vertices(p_d3d8_dev_t *dev, uint32_t src_start, uint32_t dst_idx,
                                uint32_t vtx_count, uint32_t dst_vb_handle, uint32_t flags) {
    if (!dev || !dev->state || !dev->res || dst_vb_handle == 0u) return P_D3D8_ERR_INVALID;
    if (vtx_count == 0u) return P_D3D8_OK;
    bs_mem_t *hm = dev->ctx->host_mem;

    p_d3d8_packed_draw_t pd;
    if (p_d3d8_state_pack_draw(dev, P_D3D8_PT_POINTLIST, 0u, &pd) != P_D3D8_OK) return P_D3D8_ERR_INVALID;
    uint32_t src_vb_h = pd.stream_vbs[0];
    uint32_t src_str  = pd.stream_strides[0];
    if (!src_vb_h || !src_str) return P_D3D8_ERR_INVALID;

    p_d3d8_buf_desc_t src_d, dst_d;
    uint8_t *src_sh = nullptr, *dst_sh = nullptr;
    if (!p_d3d8_res_get_buf_info(dev->res, src_vb_h, &src_d, &src_sh) ||
        !p_d3d8_res_get_buf_info(dev->res, dst_vb_handle, &dst_d, &dst_sh)) {
        return P_D3D8_ERR_INVALID;
    }
    if ((dst_d.fvf & 0x000Eu) != 0x0004u) return P_D3D8_ERR_INVALID; /* must be D3DFVF_XYZRHW */
    p_d3d8_vtx_layout_t out_l;
    if (!p_d3d8_layout_from_fvf(dst_d.fvf, &out_l)) return P_D3D8_ERR_INVALID;
    uint32_t dst_str = out_l.implied_stride[0];
    if ((uint64_t)(src_start + vtx_count) * src_str > src_d.byte_size ||
        (uint64_t)(dst_idx + vtx_count) * dst_str > dst_d.byte_size) {
        return P_D3D8_ERR_INVALID;
    }

    uint8_t *src_tmp = nullptr;
    const uint8_t *src_base = src_sh;
    if (!src_base) {
        src_tmp = (uint8_t *)bs_mem_host_alloc(hm, src_d.byte_size, 16u);
        if (!src_tmp) return P_D3D8_ERR_NOMEM;
        if (p_d3d8_svc_buf_readback(dev, src_vb_h, 0u, src_tmp, src_d.byte_size) != P_D3D8_OK) {
            bs_mem_host_free(hm, src_tmp);
            return P_D3D8_ERR_GPU;
        }
        src_base = src_tmp;
    }
    void *dst_ptr = nullptr;
    if (p_d3d8_svc_buf_lock(dev, dst_vb_handle, dst_idx * dst_str, vtx_count * dst_str, 0u, &dst_ptr) != P_D3D8_OK) {
        if (src_tmp) bs_mem_host_free(hm, src_tmp);
        return P_D3D8_ERR_INVALID;
    }

    p_d3d8_m4_t wvp, world;
    p_d3d8_matrix_t wmat;
    (void)p_d3d8_svc_get_transform(dev, P_D3D8_TS_WORLD0, &wmat);
    (void)bs_mem_copy(hm, world.m, sizeof(world.m), wmat.m, sizeof(wmat.m));
    p_d3d8_mat_mul(&pd.vs_u.world_view, &pd.vs_u.projection, &wvp);

    uint32_t cp_en = p_d3d8_state_get_rs_raw(dev->state, 136u)
                         ? (p_d3d8_state_get_rs_raw(dev->state, 152u) & 0x3Fu) : 0u;
    float cplanes[P_D3D8_MAX_CLIP_PLANES][4];
    for (uint32_t i = 0u; i < P_D3D8_MAX_CLIP_PLANES; i++) {
        (void)p_d3d8_svc_get_clip_plane(dev, i, cplanes[i]);
    }

    int      copy_data = ((flags & 1u) == 0u); /* D3DPV_DONOTCOPYDATA = 1 */
    uint32_t c_union   = 0u, c_inter = 0xFFFFFFFFu;
    const p_d3d8_vtx_elem_t *sp = &pd.layout.reg[0], *dp = &out_l.reg[0];
    float vp_x = (float)pd.vp.x, vp_y = (float)pd.vp.y;
    float vp_w = (float)pd.vp.width, vp_h = (float)pd.vp.height;

    for (uint32_t i = 0u; i < vtx_count; i++) {
        const uint8_t *s = src_base + (size_t)(src_start + i) * src_str;
        uint8_t       *d = (uint8_t *)dst_ptr + (size_t)i * dst_str;
        float pos[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        (void)bs_mem_copy(nullptr, pos, kFmtComps[sp->fmt] * 4u, s + sp->offset, kFmtComps[sp->fmt] * 4u);

        uint32_t code = 0u;
        if (pd.layout.pretransformed) {
            float w = (pos[3] != 0.0f) ? (1.0f / pos[3]) : 1.0f;
            float x = (vp_w != 0.0f) ? ((pos[0] - vp_x) / vp_w * 2.0f - 1.0f) : 0.0f;
            float y = (vp_h != 0.0f) ? (1.0f - (pos[1] - vp_y) / vp_h * 2.0f) : 0.0f;
            float zr = pd.vp.max_z - pd.vp.min_z;
            float z = (zr != 0.0f) ? ((pos[2] - pd.vp.min_z) / zr) : pos[2];
            code = frustum_clip_code(x * w, y * w, z * w, w);
        } else {
            float vin[4] = { pos[0], pos[1], pos[2], 1.0f }, clip[4];
            p_d3d8_mat_xform4(vin, &wvp, clip);
            code = frustum_clip_code(clip[0], clip[1], clip[2], clip[3]);
            if (cp_en) {
                float wp[4];
                p_d3d8_mat_xform4(vin, &world, wp);
                for (uint32_t pl = 0u; pl < P_D3D8_MAX_CLIP_PLANES; pl++) {
                    if (((cp_en >> pl) & 1u) != 0u) {
                        float dist = cplanes[pl][0] * wp[0] + cplanes[pl][1] * wp[1] +
                                     cplanes[pl][2] * wp[2] + cplanes[pl][3] * wp[3];
                        if (dist < 0.0f) code |= 0x040u << pl;
                    }
                }
            }
            if (clip[3] != 0.0f) {
                float x = clip[0] / clip[3], y = clip[1] / clip[3], z = clip[2] / clip[3];
                pos[0] = (x + 1.0f) * vp_w * 0.5f + vp_x;
                pos[1] = (1.0f - y) * vp_h * 0.5f + vp_y;
                pos[2] = z * (pd.vp.max_z - pd.vp.min_z) + pd.vp.min_z;
                pos[3] = 1.0f / clip[3];
            } else {
                (void)bs_mem_copy(nullptr, pos, 16u, clip, 16u);
            }
        }
        c_union |= code;
        c_inter &= code;
        (void)bs_mem_copy(nullptr, d + dp->offset, 16u, pos, 16u);
        if (!copy_data) continue;

        if (out_l.reg[5].present) {
            uint32_t c = 0xFFFFFFFFu;
            if (pd.layout.reg[5].present) (void)bs_mem_copy(nullptr, &c, 4u, s + pd.layout.reg[5].offset, 4u);
            (void)bs_mem_copy(nullptr, d + out_l.reg[5].offset, 4u, &c, 4u);
        }
        if (out_l.reg[6].present) {
            uint32_t c = 0xFF000000u;
            if (pd.layout.reg[6].present) (void)bs_mem_copy(nullptr, &c, 4u, s + pd.layout.reg[6].offset, 4u);
            (void)bs_mem_copy(nullptr, d + out_l.reg[6].offset, 4u, &c, 4u);
        }
        if (out_l.reg[4].present) {
            float ps = 1.0f;
            if (pd.layout.reg[4].present) (void)bs_mem_copy(nullptr, &ps, 4u, s + pd.layout.reg[4].offset, 4u);
            (void)bs_mem_copy(nullptr, d + out_l.reg[4].offset, 4u, &ps, 4u);
        }
        for (uint32_t tc = 0u; tc < P_D3D8_MAX_STAGES; tc++) {
            const p_d3d8_vtx_elem_t *oe = &out_l.reg[7u + tc];
            if (!oe->present) continue;
            const p_d3d8_vtx_elem_t *ie = &pd.layout.reg[7u + tc];
            uint32_t need = kFmtComps[oe->fmt], have = ie->present ? kFmtComps[ie->fmt] : 0u;
            for (uint32_t q = 0u; q < need; q++) {
                float v = 0.0f;
                if (q < have) (void)bs_mem_copy(nullptr, &v, 4u, s + ie->offset + q * 4u, 4u);
                (void)bs_mem_copy(nullptr, d + oe->offset + q * 4u, 4u, &v, 4u);
            }
        }
    }

    p_d3d8_state_merge_clip_status(dev->state, c_union, c_inter);
    (void)p_d3d8_svc_buf_unlock(dev, dst_vb_handle);
    if (src_tmp) bs_mem_host_free(hm, src_tmp);
    return P_D3D8_OK;
}
