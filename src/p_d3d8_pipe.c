/*
 * d3d8.patron/src/p_d3d8_pipe.c
 * Pure-C23 AOT Metal 4 AIR Library Loader, Smelter Utility Kernels, and Hashed
 * PSO / Depth-Stencil / Sampler Caches.
 *
 * Calls strictly "forge.shader.v1", "forge.pso.v1", "forge.resource.v1",
 * "forge.temper.v1", and Bellows — ZERO runtime MSL, ZERO mutable globals, ZERO raw libc.
 */
#include "p_d3d8_internal.h"
#include "p_d3d8_kit_shader.h"

#include "bs_bellows_hash.h"

#include <stddef.h>
#include <stdint.h>

#define D3D8_PIPE_UTIL_AIR_CAP 65536u
#define D3D8_CACHE_INIT_CAP    64u

typedef struct d3d8_pso_ent {
    uint64_t         hash;
    p_d3d8_pso_key_t key;
    bs_pso_id        pso;
} d3d8_pso_ent_t;

typedef struct d3d8_ds_ent {
    uint64_t        hash;
    p_d3d8_ds_key_t key;
    bs_ds_id        ds;
} d3d8_ds_ent_t;

typedef struct d3d8_smp_ent {
    uint64_t         hash;
    p_d3d8_smp_key_t key;
    bs_smp_id        smp;
} d3d8_smp_ent_t;

typedef struct d3d8_sh_ent {
    uint64_t  hash;
    uint32_t  kind;
    bs_lib_id vlib;
    bs_lib_id flib;
    uint8_t   fs_tbdr_flags;
    uint8_t   _pad[3];
} d3d8_sh_ent_t;

struct p_d3d8_pipe_cache {
    p_d3d8_dev_t   *dev;
    bs_lock_t       lock;
    bs_lib_id       ffp_lib;
    bs_lib_id       clear_lib;
    bs_lib_id       fan_lib;
    bs_cpso_id      fan_cpso;
    d3d8_sh_ent_t  *sh_pairs;
    uint32_t        sh_cnt;
    uint32_t        sh_cap;
    d3d8_pso_ent_t *psos;
    uint32_t        pso_cnt;
    uint32_t        pso_cap;
    d3d8_ds_ent_t  *dss;
    uint32_t        ds_cnt;
    uint32_t        ds_cap;
    d3d8_smp_ent_t *smps;
    uint32_t        smp_cnt;
    uint32_t        smp_cap;
};

static void d3d8_copy_name(char *dst, size_t cap, const char *src) {
    size_t i = 0u;
    if (src) {
        while (i + 1u < cap && src[i] != '\0') { dst[i] = src[i]; i++; }
    }
    dst[i] = '\0';
}

/* ============================================================================
 * D3D8 -> Metal 4 Immutable Mapping Tables (verified against macOS 27.2 SDK)
 * ============================================================================ */
typedef struct d3d8_entry_pair {
    const char *vs;
    const char *fs;
    uint8_t     use_clear_lib;
    uint8_t     raster_discard;
    uint8_t     has_fs_discard;
    uint8_t     accepts_spec;
} d3d8_entry_pair_t;

static const d3d8_entry_pair_t kPipeEntries[P_D3D8_PIPE_KIND_COUNT] = {
    { "engine_ffp_vs",          "engine_ffp_fs",           0u, 0u, 0u, 1u }, /* FFP */
    { "engine_vs_program",      "engine_ffp_fs",           0u, 0u, 0u, 1u }, /* VS_PROG+FFP */
    { "engine_ffp_vs",          "engine_ps_program",       0u, 0u, 1u, 1u }, /* FFP+PS_PROG */
    { "engine_vs_program",      "engine_ps_program",       0u, 0u, 1u, 1u }, /* VS+PS_PROG */
    { "engine_present_vs",      "engine_present_fs",       0u, 0u, 0u, 0u }, /* PRESENT */
    { "engine_present_vs",      "engine_present_gamma_fs", 0u, 0u, 0u, 0u }, /* PRESENT_GAMMA */
    { "engine_cursor_vs",       "engine_cursor_fs",        0u, 0u, 1u, 0u }, /* CURSOR */
    { "engine_present_vs",      "engine_palette_fs",       0u, 0u, 0u, 0u }, /* PALETTE */
    { "engine_present_vs",      "engine_blit_fs",          0u, 0u, 0u, 0u }, /* BLIT */
    { "vs_clear",               "fs_clear",                1u, 0u, 0u, 0u }, /* SMELTER_CLEAR */
    { "engine_ffp_clip_vs",     "",                        0u, 1u, 0u, 1u }, /* FFP_CLIP */
    { "engine_vs_program_clip", "",                        0u, 1u, 0u, 1u }, /* VS_PROG_CLIP */
};

/* D3DBLEND (1..13) -> MTLBlendFactor (0..10) */
static const uint8_t kD3dToMtlBlend[14] = {
    1u,  /* 0 invalid -> One */
    0u,  /* 1 ZERO */
    1u,  /* 2 ONE */
    2u,  /* 3 SRCCOLOR */
    3u,  /* 4 INVSRCCOLOR */
    4u,  /* 5 SRCALPHA */
    5u,  /* 6 INVSRCALPHA */
    8u,  /* 7 DESTALPHA */
    9u,  /* 8 INVDESTALPHA */
    6u,  /* 9 DESTCOLOR */
    7u,  /* 10 INVDESTCOLOR */
    10u, /* 11 SRCALPHASAT */
    4u,  /* 12 BOTHSRCALPHA (dst overridden to INVSRCALPHA) */
    5u,  /* 13 BOTHINVSRCALPHA (dst overridden to SRCALPHA) */
};

/* D3DBLENDOP (1..5) -> MTLBlendOperation (0..4) */
static const uint8_t kD3dToMtlBlendOp[6] = { 0u, 0u, 1u, 2u, 3u, 4u };

/* D3DCMPFUNC (1..8) -> MTLCompareFunction (0..7) */
static const uint8_t kD3dToMtlCmp[9] = { 7u, 0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u };

/* D3DSTENCILOP (1..8) -> MTLStencilOperation (0..7) */
static const uint8_t kD3dToMtlStencil[9] = { 0u, 0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u };

/* D3DTEXTUREADDRESS (1..5) -> MTLSamplerAddressMode (0..5) */
static const uint8_t kD3dToMtlAddr[6] = {
    2u, /* 0 -> Repeat */
    2u, /* 1 WRAP -> Repeat */
    3u, /* 2 MIRROR -> MirrorRepeat */
    0u, /* 3 CLAMP -> ClampToEdge */
    5u, /* 4 BORDER -> ClampToBorderColor */
    1u, /* 5 MIRRORONCE -> MirrorClampToEdge */
};

static uint32_t d3d8_map_write_mask(uint8_t d3d_mask) {
    /* D3D8 R=1,G=2,B=4,A=8 -> Apple MTLColorWriteMask R=8,G=4,B=2,A=1 (0x10u -> None) */
    uint32_t m = ((d3d_mask & 1u) ? 8u : 0u) | ((d3d_mask & 2u) ? 4u : 0u) |
                 ((d3d_mask & 4u) ? 2u : 0u) | ((d3d_mask & 8u) ? 1u : 0u);
    return (m == 0u) ? 0x10u : m;
}

static uint32_t d3d8_pack_blend_factors(uint8_t src_b, uint8_t dst_b) {
    uint32_t sf = (src_b <= 13u) ? kD3dToMtlBlend[src_b] : 1u;
    uint32_t df = (dst_b <= 13u) ? kD3dToMtlBlend[dst_b] : 0u;
    if (src_b == 12u)      { sf = 4u; df = 5u; } /* BOTHSRCALPHA */
    else if (src_b == 13u) { sf = 5u; df = 4u; } /* BOTHINVSRCALPHA */
    return (sf & 31u) | ((df & 31u) << 5) | ((sf & 31u) << 10) | ((df & 31u) << 15);
}

/* ============================================================================
 * Lifecycle: Load AOT AIR + Smelter Utility Kernels via "forge.shader.v1"
 * ============================================================================ */
static bs_lib_id d3d8_submit_smelter_util(p_d3d8_ctx_t *c, bs_smelter_util_kind_t kind) {
    bs_lib_id inv = { 0ull };
    if (!c->shader_svc->vt->get_util_air || !c->shader_svc->vt->submit_lib) return inv;
    uint8_t *buf = (uint8_t *)bs_mem_host_alloc(c->host_mem, D3D8_PIPE_UTIL_AIR_CAP, 16u);
    if (!buf) return inv;
    uint32_t n = c->shader_svc->vt->get_util_air(kind, nullptr, buf, D3D8_PIPE_UTIL_AIR_CAP);
    bs_lib_id lid = inv;
    if (n >= 4u) {
        lid = c->shader_svc->vt->submit_lib(c->shader_svc->shader, BS_CORE_LIB_FLAG_AIR_BINARY,
                                            0u, buf, n);
    }
    bs_mem_host_free(c->host_mem, buf);
    return lid;
}

p_d3d8_pipe_cache_t *p_d3d8_pipe_cache_create(p_d3d8_dev_t *dev) {
    if (!dev || !dev->ctx) return nullptr;
    p_d3d8_ctx_t *c  = dev->ctx;
    bs_mem_t     *hm = c->host_mem;
    p_d3d8_pipe_cache_t *pc = (p_d3d8_pipe_cache_t *)bs_mem_host_calloc(hm, 1u, sizeof(*pc));
    if (!pc) return nullptr;
    pc->dev  = dev;
    pc->lock = (bs_lock_t)BS_LOCK_INIT;

    pc->ffp_lib = c->shader_svc->vt->submit_lib(c->shader_svc->shader,
                                                BS_CORE_LIB_FLAG_AIR_BINARY, 0u,
                                                p_d3d8_ffp_air_bytes(), p_d3d8_ffp_air_len());
    pc->clear_lib = d3d8_submit_smelter_util(c, BS_SMELTER_UTIL_CLEAR);
    pc->fan_lib   = d3d8_submit_smelter_util(c, BS_SMELTER_UTIL_FAN_IB);
    if (!BS_LIB_ID_IS_VALID(pc->ffp_lib) || !BS_LIB_ID_IS_VALID(pc->clear_lib) ||
        !BS_LIB_ID_IS_VALID(pc->fan_lib)) {
        p_d3d8_pipe_cache_destroy(pc);
        return nullptr;
    }

    bs_core_compute_pso_desc_t cd;
    (void)bs_mem_zero(hm, &cd, sizeof(cd));
    d3d8_copy_name(cd.cs_entry, sizeof(cd.cs_entry), "cs_expand_fan_ib");
    cd.wg_x      = 64u;
    cd.wg_y      = 1u;
    cd.wg_z      = 1u;
    pc->fan_cpso = c->pso_svc->vt->submit_cpso(c->pso_svc->shader, &cd, pc->fan_lib, nullptr, 0u);
    if (!BS_CPSO_ID_IS_VALID(pc->fan_cpso)) {
        p_d3d8_pipe_cache_destroy(pc);
        return nullptr;
    }

    pc->sh_pairs = (d3d8_sh_ent_t *)bs_mem_host_calloc(hm, D3D8_CACHE_INIT_CAP, sizeof(*pc->sh_pairs));
    pc->psos     = (d3d8_pso_ent_t *)bs_mem_host_calloc(hm, D3D8_CACHE_INIT_CAP, sizeof(*pc->psos));
    pc->dss      = (d3d8_ds_ent_t *)bs_mem_host_calloc(hm, D3D8_CACHE_INIT_CAP, sizeof(*pc->dss));
    pc->smps     = (d3d8_smp_ent_t *)bs_mem_host_calloc(hm, D3D8_CACHE_INIT_CAP, sizeof(*pc->smps));
    if (!pc->sh_pairs || !pc->psos || !pc->dss || !pc->smps) {
        p_d3d8_pipe_cache_destroy(pc);
        return nullptr;
    }
    pc->sh_cap  = D3D8_CACHE_INIT_CAP;
    pc->pso_cap = D3D8_CACHE_INIT_CAP;
    pc->ds_cap  = D3D8_CACHE_INIT_CAP;
    pc->smp_cap = D3D8_CACHE_INIT_CAP;
    return pc;
}

void p_d3d8_pipe_cache_destroy(p_d3d8_pipe_cache_t *pc) {
    if (!pc || !pc->dev || !pc->dev->ctx) return;
    p_d3d8_ctx_t *c = pc->dev->ctx;
    uint64_t ser    = p_d3d8_retire_serial(c);

    if (c->pso_svc && c->pso_svc->vt && c->pso_svc->vt->flush_compiles) {
        c->pso_svc->vt->flush_compiles(c->pso_svc->shader);
    }
    for (uint32_t i = 0u; i < pc->pso_cnt; i++) {
        if (BS_PSO_ID_IS_VALID(pc->psos[i].pso)) {
            c->pso_svc->vt->destroy_pso(c->pso_svc->shader, pc->psos[i].pso, ser);
        }
    }
    for (uint32_t i = 0u; i < pc->sh_cnt; i++) {
        if (BS_LIB_ID_IS_VALID(pc->sh_pairs[i].vlib)) {
            c->shader_svc->vt->destroy_lib(c->shader_svc->shader, pc->sh_pairs[i].vlib, ser);
        }
        if (BS_LIB_ID_IS_VALID(pc->sh_pairs[i].flib)) {
            c->shader_svc->vt->destroy_lib(c->shader_svc->shader, pc->sh_pairs[i].flib, ser);
        }
    }
    for (uint32_t i = 0u; i < pc->ds_cnt; i++) {
        if (BS_DS_ID_IS_VALID(pc->dss[i].ds)) {
            c->pso_svc->vt->destroy_ds(c->pso_svc->shader, pc->dss[i].ds, ser);
        }
    }
    for (uint32_t i = 0u; i < pc->smp_cnt; i++) {
        if (BS_SMP_ID_IS_VALID(pc->smps[i].smp)) {
            c->res_svc->vt->destroy_smp(c->res_svc->res, pc->smps[i].smp, ser);
        }
    }
    if (BS_CPSO_ID_IS_VALID(pc->fan_cpso)) {
        c->pso_svc->vt->destroy_cpso(c->pso_svc->shader, pc->fan_cpso, ser);
    }
    if (BS_LIB_ID_IS_VALID(pc->fan_lib))   c->shader_svc->vt->destroy_lib(c->shader_svc->shader, pc->fan_lib, ser);
    if (BS_LIB_ID_IS_VALID(pc->clear_lib)) c->shader_svc->vt->destroy_lib(c->shader_svc->shader, pc->clear_lib, ser);
    if (BS_LIB_ID_IS_VALID(pc->ffp_lib))   c->shader_svc->vt->destroy_lib(c->shader_svc->shader, pc->ffp_lib, ser);

    bs_mem_host_free(c->host_mem, pc->sh_pairs);
    bs_mem_host_free(c->host_mem, pc->psos);
    bs_mem_host_free(c->host_mem, pc->dss);
    bs_mem_host_free(c->host_mem, pc->smps);
    bs_mem_host_free(c->host_mem, pc);
}

/* ============================================================================
 * Function Constant Specialization & PSO Cache
 * ============================================================================ */
static void spec_push_u32(bs_core_spec_const_t *arr, uint32_t *cnt, uint32_t idx, uint32_t val) {
    bs_core_spec_const_t *s = &arr[(*cnt)++];
    s->index = idx;
    s->type  = BS_CORE_SPEC_UINT32;
    (void)bs_mem_zero(nullptr, s->value, sizeof(s->value));
    (void)bs_mem_copy(nullptr, s->value, sizeof(s->value), &val, sizeof(val));
}

static void spec_push_bool(bs_core_spec_const_t *arr, uint32_t *cnt, uint32_t idx, uint8_t val) {
    bs_core_spec_const_t *s = &arr[(*cnt)++];
    s->index = idx;
    s->type  = BS_CORE_SPEC_BOOL;
    (void)bs_mem_zero(nullptr, s->value, sizeof(s->value));
    s->value[0] = val ? 1u : 0u;
}

static void d3d8_build_specs(const p_d3d8_pso_key_t *k,
                             bs_core_spec_const_t vs_sp[16], uint32_t *vs_cnt,
                             bs_core_spec_const_t fs_sp[40], uint32_t *fs_cnt) {
    *vs_cnt = 0u;
    *fs_cnt = 0u;
    if (!k->has_spec) return;

    /* VS specialization constants */
    spec_push_u32(vs_sp, vs_cnt, P_D3D8_FC_TEXCOORDS, k->texcoords);
    spec_push_bool(vs_sp, vs_cnt, P_D3D8_FC_FLAT, k->flat);
    if (k->kind == P_D3D8_PIPE_FFP || k->kind == P_D3D8_PIPE_FFP_PS_PROG ||
        k->kind == P_D3D8_PIPE_FFP_CLIP) {
        spec_push_u32(vs_sp, vs_cnt, P_D3D8_FC_LIGHTS, k->lights);
    }
    spec_push_u32(vs_sp, vs_cnt, P_D3D8_FC_WRAP, k->wrap_bits);
    spec_push_bool(vs_sp, vs_cnt, P_D3D8_FC_POINT_SPRITE, k->point_sprite);
    spec_push_u32(vs_sp, vs_cnt, P_D3D8_FC_CLIP_PLANES, k->clip_planes);
    spec_push_bool(vs_sp, vs_cnt, P_D3D8_FC_W_DEPTH, k->w_depth);
    spec_push_bool(vs_sp, vs_cnt, P_D3D8_FC_LINE_PATTERN, k->line_pattern);
    spec_push_bool(vs_sp, vs_cnt, P_D3D8_FC_LINE_EXTEND, k->line_extend);

    if (k->kind == P_D3D8_PIPE_FFP_CLIP || k->kind == P_D3D8_PIPE_VS_PROG_CLIP) return;

    /* FS specialization constants */
    spec_push_u32(fs_sp, fs_cnt, P_D3D8_FC_TEXCOORDS, k->texcoords);
    spec_push_bool(fs_sp, fs_cnt, P_D3D8_FC_FLAT, k->flat);
    spec_push_u32(fs_sp, fs_cnt, P_D3D8_FC_ALPHA_FUNC, k->alpha_func);
    spec_push_u32(fs_sp, fs_cnt, P_D3D8_FC_FS_FLAGS, k->fs_flags);
    spec_push_u32(fs_sp, fs_cnt, P_D3D8_FC_WRAP, k->wrap_bits);
    spec_push_bool(fs_sp, fs_cnt, P_D3D8_FC_POINT_SPRITE, k->point_sprite);
    spec_push_u32(fs_sp, fs_cnt, P_D3D8_FC_BORDER, k->border_mask);
    spec_push_bool(fs_sp, fs_cnt, P_D3D8_FC_W_DEPTH, k->w_depth);
    spec_push_bool(fs_sp, fs_cnt, P_D3D8_FC_LINE_PATTERN, k->line_pattern);
    spec_push_u32(fs_sp, fs_cnt, P_D3D8_FC_DITHER, k->dither_layout);
    spec_push_u32(fs_sp, fs_cnt, P_D3D8_FC_SHADER_BLEND, k->shader_blend_word);
    if (k->kind == P_D3D8_PIPE_FFP || k->kind == P_D3D8_PIPE_VS_PROG_FFP) {
        spec_push_u32(fs_sp, fs_cnt, P_D3D8_FC_ACTIVE_STAGES, k->active_stages);
        for (uint32_t i = 0u; i < k->active_stages && i < 8u; i++) {
            spec_push_u32(fs_sp, fs_cnt, P_D3D8_FC_COLOR_BASE + i, k->stage_color[i]);
            spec_push_u32(fs_sp, fs_cnt, P_D3D8_FC_ALPHA_BASE + i, k->stage_alpha[i]);
            spec_push_u32(fs_sp, fs_cnt, P_D3D8_FC_EXTRA_BASE + i, k->stage_extra[i]);
        }
    }
}

static int d3d8_pipe_is_kit_util(uint8_t kind) {
    return kind == P_D3D8_PIPE_PRESENT || kind == P_D3D8_PIPE_PRESENT_GAMMA ||
           kind == P_D3D8_PIPE_CURSOR || kind == P_D3D8_PIPE_PALETTE ||
           kind == P_D3D8_PIPE_BLIT;
}

static int d3d8_pipe_get_kit_libs(p_d3d8_pipe_cache_t *pc, const p_d3d8_pso_key_t *key,
                                  bs_lib_id *out_vlib, bs_lib_id *out_flib,
                                  uint8_t *out_tbdr_flags) {
    p_d3d8_ctx_t *c = pc->dev->ctx;
    uint64_t sh_h = bs_hash_fnv64_u64(BS_HASH_FNV64_SEED, (uint64_t)key->kind);

    bs_lock_lock(&pc->lock);
    for (uint32_t i = 0u; i < pc->sh_cnt; i++) {
        if (pc->sh_pairs[i].kind == key->kind && pc->sh_pairs[i].hash == sh_h) {
            *out_vlib       = pc->sh_pairs[i].vlib;
            *out_flib       = pc->sh_pairs[i].flib;
            *out_tbdr_flags = pc->sh_pairs[i].fs_tbdr_flags;
            bs_lock_unlock(&pc->lock);
            return 1;
        }
    }
    bs_lock_unlock(&pc->lock);

    p_d3d8_kit_deps_t kd;
    (void)bs_mem_zero(c->host_mem, &kd, sizeof(kd));
    kd.smelter     = c->shader_svc->smelter;
    kd.shader_vt   = &c->shader_vt;
    kd.host_mem    = c->host_mem;
    kd.argbuf_slot = P_D3D8_SLOT_DRAW_ARGBUF;
    if (pc->dev->bind) {
        p_d3d8_bind_get_layout(pc->dev->bind, nullptr, kd.slots);
    }

    p_d3d8_kit_compiled_pair_t cp;
    int rc = p_d3d8_kit_compile_util(&kd, key->kind, &cp);
    if (rc != BS_SMELTER_OK || !cp.vs_air || cp.vs_len < 4u || !cp.fs_air || cp.fs_len < 4u) {
        p_d3d8_kit_free_pair(c->host_mem, &cp);
        return 0;
    }

    bs_lib_id vl = c->shader_svc->vt->submit_lib(c->shader_svc->shader, BS_CORE_LIB_FLAG_AIR_BINARY,
                                                 0u, cp.vs_air, cp.vs_len);
    bs_lib_id fl = c->shader_svc->vt->submit_lib(c->shader_svc->shader, BS_CORE_LIB_FLAG_AIR_BINARY,
                                                 0u, cp.fs_air, cp.fs_len);
    uint8_t tbdr = cp.fs_art.fs_tbdr_flags;
    p_d3d8_kit_free_pair(c->host_mem, &cp);
    if (!BS_LIB_ID_IS_VALID(vl) || !BS_LIB_ID_IS_VALID(fl)) {
        uint64_t ser = p_d3d8_retire_serial(c);
        if (BS_LIB_ID_IS_VALID(vl)) c->shader_svc->vt->destroy_lib(c->shader_svc->shader, vl, ser);
        if (BS_LIB_ID_IS_VALID(fl)) c->shader_svc->vt->destroy_lib(c->shader_svc->shader, fl, ser);
        return 0;
    }

    bs_lock_lock(&pc->lock);
    if (pc->sh_cnt >= pc->sh_cap) {
        uint32_t ncap = pc->sh_cap * 2u;
        d3d8_sh_ent_t *ns = (d3d8_sh_ent_t *)bs_mem_host_calloc(c->host_mem, ncap, sizeof(*ns));
        if (!ns) {
            bs_lock_unlock(&pc->lock);
            uint64_t ser = p_d3d8_retire_serial(c);
            c->shader_svc->vt->destroy_lib(c->shader_svc->shader, vl, ser);
            c->shader_svc->vt->destroy_lib(c->shader_svc->shader, fl, ser);
            return 0;
        }
        (void)bs_mem_copy(c->host_mem, ns, (size_t)ncap * sizeof(*ns),
                          pc->sh_pairs, (size_t)pc->sh_cnt * sizeof(*ns));
        bs_mem_host_free(c->host_mem, pc->sh_pairs);
        pc->sh_pairs = ns;
        pc->sh_cap   = ncap;
    }
    pc->sh_pairs[pc->sh_cnt].hash          = sh_h;
    pc->sh_pairs[pc->sh_cnt].kind          = key->kind;
    pc->sh_pairs[pc->sh_cnt].vlib          = vl;
    pc->sh_pairs[pc->sh_cnt].flib          = fl;
    pc->sh_pairs[pc->sh_cnt].fs_tbdr_flags = tbdr;
    pc->sh_cnt++;
    bs_lock_unlock(&pc->lock);

    *out_vlib       = vl;
    *out_flib       = fl;
    *out_tbdr_flags = tbdr;
    return 1;
}

bs_pso_id p_d3d8_pipe_get_pso(p_d3d8_pipe_cache_t *pc, const p_d3d8_pso_key_t *key) {
    bs_pso_id inv = { 0ull };
    if (!pc || !key || key->kind >= P_D3D8_PIPE_KIND_COUNT) return inv;
    p_d3d8_ctx_t *c = pc->dev->ctx;
    uint64_t h = bs_hash_fnv64_bytes(BS_HASH_FNV64_SEED, key, sizeof(*key));

    bs_lock_lock(&pc->lock);
    for (uint32_t i = 0u; i < pc->pso_cnt; i++) {
        if (pc->psos[i].hash == h && bs_mem_cmp(&pc->psos[i].key, key, sizeof(*key)) == 0) {
            bs_pso_id hit = pc->psos[i].pso;
            bs_lock_unlock(&pc->lock);
            return hit;
        }
    }
    bs_lock_unlock(&pc->lock);

    const d3d8_entry_pair_t *ep = &kPipeEntries[key->kind];
    bs_core_pso_desc_t pd;
    (void)bs_mem_zero(c->host_mem, &pd, sizeof(pd));
    pd.color_format     = key->color_mtl_fmt;
    pd.depth_format     = key->depth_mtl_fmt;
    pd.sample_count     = key->sample_count ? key->sample_count : 1u;
    pd.color_write_mask = d3d8_map_write_mask(key->color_write_mask);
    d3d8_copy_name(pd.vs_entry, sizeof(pd.vs_entry), ep->vs);
    d3d8_copy_name(pd.fs_entry, sizeof(pd.fs_entry), ep->fs);

    if (key->blend_enable && key->shader_blend_word == 0u) {
        uint32_t bop    = (key->blend_op <= 5u) ? kD3dToMtlBlendOp[key->blend_op] : 0u;
        pd.blend_enable = 1u | (bop << 1);
        pd.blend_factors = d3d8_pack_blend_factors(key->src_blend, key->dst_blend);
    }
    if (ep->raster_discard) pd.pso_flags |= BS_CORE_PSO_FLAG_RASTER_DISCARD;
    if (ep->has_fs_discard || key->alpha_func != 0u || key->line_pattern != 0u) {
        pd.pso_flags |= BS_CORE_PSO_FLAG_FS_DISCARD;
    }
    if (key->w_depth != 0u) pd.pso_flags |= BS_CORE_PSO_FLAG_FS_DEPTH_OUT;

    bs_lib_id vlib = { 0ull };
    bs_lib_id flib = { 0ull };
    bs_core_spec_const_t vs_sp[16], fs_sp[40];
    uint32_t vs_cnt = 0u, fs_cnt = 0u;
    if (d3d8_pipe_is_kit_util(key->kind)) {
        uint8_t tbdr_flags = 0u;
        if (!d3d8_pipe_get_kit_libs(pc, key, &vlib, &flib, &tbdr_flags)) return inv;
        if (tbdr_flags & BS_SMELTER_FS_FLAG_DISCARD)   pd.pso_flags |= BS_CORE_PSO_FLAG_FS_DISCARD;
        if (tbdr_flags & BS_SMELTER_FS_FLAG_DEPTH_OUT) pd.pso_flags |= BS_CORE_PSO_FLAG_FS_DEPTH_OUT;
    } else {
        if (ep->accepts_spec) d3d8_build_specs(key, vs_sp, &vs_cnt, fs_sp, &fs_cnt);
        vlib = ep->use_clear_lib ? pc->clear_lib : pc->ffp_lib;
        flib = ep->raster_discard ? (bs_lib_id){ 0ull } : vlib;
    }
    bs_pso_id pid = c->pso_svc->vt->submit_pso(c->pso_svc->shader, &pd, vlib, flib,
                                               vs_cnt ? vs_sp : nullptr, vs_cnt,
                                               fs_cnt ? fs_sp : nullptr, fs_cnt);
    if (!BS_PSO_ID_IS_VALID(pid)) return inv;

    bs_lock_lock(&pc->lock);
    if (pc->pso_cnt >= pc->pso_cap) {
        uint32_t ncap = pc->pso_cap * 2u;
        d3d8_pso_ent_t *np = (d3d8_pso_ent_t *)bs_mem_host_calloc(c->host_mem, ncap, sizeof(*np));
        if (!np) {
            bs_lock_unlock(&pc->lock);
            c->pso_svc->vt->destroy_pso(c->pso_svc->shader, pid, p_d3d8_retire_serial(c));
            return inv;
        }
        (void)bs_mem_copy(c->host_mem, np, (size_t)ncap * sizeof(*np),
                          pc->psos, (size_t)pc->pso_cnt * sizeof(*np));
        bs_mem_host_free(c->host_mem, pc->psos);
        pc->psos    = np;
        pc->pso_cap = ncap;
    }
    pc->psos[pc->pso_cnt].hash = h;
    pc->psos[pc->pso_cnt].key  = *key;
    pc->psos[pc->pso_cnt].pso  = pid;
    pc->pso_cnt++;
    bs_lock_unlock(&pc->lock);
    return pid;
}

/* ============================================================================
 * Hashed Depth-Stencil & Sampler Caches
 * ============================================================================ */
bs_ds_id p_d3d8_pipe_get_ds(p_d3d8_pipe_cache_t *pc, const p_d3d8_ds_key_t *key) {
    bs_ds_id inv = { 0ull };
    if (!pc || !key) return inv;
    p_d3d8_ctx_t *c = pc->dev->ctx;
    uint64_t h = bs_hash_fnv64_bytes(BS_HASH_FNV64_SEED, key, sizeof(*key));

    bs_lock_lock(&pc->lock);
    for (uint32_t i = 0u; i < pc->ds_cnt; i++) {
        if (pc->dss[i].hash == h && bs_mem_cmp(&pc->dss[i].key, key, sizeof(*key)) == 0) {
            bs_ds_id hit = pc->dss[i].ds;
            bs_lock_unlock(&pc->lock);
            return hit;
        }
    }
    bs_lock_unlock(&pc->lock);

    bs_core_ds_stencil_desc_t dd;
    (void)bs_mem_zero(c->host_mem, &dd, sizeof(dd));
    dd.depth_compare_func = key->z_enable
                                ? ((key->z_func <= 8u) ? kD3dToMtlCmp[key->z_func] : 3u)
                                : 7u; /* Always */
    dd.depth_write_enable = (key->z_enable && key->z_write) ? 1u : 0u;
    dd.stencil_enable     = key->stencil_enable ? 1u : 0u;
    if (key->stencil_enable) {
        dd.front.fail_op       = (key->stencil_fail <= 8u) ? kD3dToMtlStencil[key->stencil_fail] : 0u;
        dd.front.depth_fail_op = (key->stencil_zfail <= 8u) ? kD3dToMtlStencil[key->stencil_zfail] : 0u;
        dd.front.pass_op       = (key->stencil_pass <= 8u) ? kD3dToMtlStencil[key->stencil_pass] : 0u;
        dd.front.compare_func  = (key->stencil_func <= 8u) ? kD3dToMtlCmp[key->stencil_func] : 7u;
        dd.front.read_mask     = key->stencil_rmask;
        dd.front.write_mask    = key->stencil_wmask;
        dd.back                = dd.front; /* D3D8 stencil is single-sided */
    }
    bs_ds_id dsid = c->pso_svc->vt->create_ds(c->pso_svc->shader, &dd);
    if (!BS_DS_ID_IS_VALID(dsid)) return inv;

    bs_lock_lock(&pc->lock);
    if (pc->ds_cnt >= pc->ds_cap) {
        uint32_t ncap = pc->ds_cap * 2u;
        d3d8_ds_ent_t *nd = (d3d8_ds_ent_t *)bs_mem_host_calloc(c->host_mem, ncap, sizeof(*nd));
        if (!nd) {
            bs_lock_unlock(&pc->lock);
            c->pso_svc->vt->destroy_ds(c->pso_svc->shader, dsid, p_d3d8_retire_serial(c));
            return inv;
        }
        (void)bs_mem_copy(c->host_mem, nd, (size_t)ncap * sizeof(*nd),
                          pc->dss, (size_t)pc->ds_cnt * sizeof(*nd));
        bs_mem_host_free(c->host_mem, pc->dss);
        pc->dss    = nd;
        pc->ds_cap = ncap;
    }
    pc->dss[pc->ds_cnt].hash = h;
    pc->dss[pc->ds_cnt].key  = *key;
    pc->dss[pc->ds_cnt].ds   = dsid;
    pc->ds_cnt++;
    bs_lock_unlock(&pc->lock);
    return dsid;
}

bs_smp_id p_d3d8_pipe_get_smp(p_d3d8_pipe_cache_t *pc, const p_d3d8_smp_key_t *key) {
    bs_smp_id inv = { 0ull };
    if (!pc || !key) return inv;
    p_d3d8_ctx_t *c = pc->dev->ctx;
    uint64_t h = bs_hash_fnv64_bytes(BS_HASH_FNV64_SEED, key, sizeof(*key));

    bs_lock_lock(&pc->lock);
    for (uint32_t i = 0u; i < pc->smp_cnt; i++) {
        if (pc->smps[i].hash == h && bs_mem_cmp(&pc->smps[i].key, key, sizeof(*key)) == 0) {
            bs_smp_id hit = pc->smps[i].smp;
            bs_lock_unlock(&pc->lock);
            return hit;
        }
    }
    bs_lock_unlock(&pc->lock);

    uint32_t min_lin  = (key->min_filter >= 2u) ? 1u : 0u;
    uint32_t mag_lin  = (key->mag_filter >= 2u) ? 1u : 0u;
    uint32_t mip_mode = (key->mip_filter == 0u) ? 3u : ((key->mip_filter == 1u) ? 1u : 2u);
    uint32_t aniso    = (key->min_filter == 3u || key->mag_filter == 3u) ? key->max_aniso : 1u;
    if (aniso > 15u) aniso = 15u; /* Core packs max_aniso in 4 bits (bits 4..7) */

    uint32_t bc = key->border_mode & 3u;
    if (key->alpha0_tex && bc == 1u && c->temper_svc->vt->has_feature(
            c->temper_svc->temper, BS_TEMPER_FEAT_ALPHA0_BORDER_ERRATA)) {
        bc = 0u; /* Apple7+ AGX errata: OpaqueBlack incompatible with alpha-0 packed formats */
    }

    uint32_t su = (key->addr_u <= 5u) ? kD3dToMtlAddr[key->addr_u] : 2u;
    uint32_t sv = (key->addr_v <= 5u) ? kD3dToMtlAddr[key->addr_v] : 2u;
    uint32_t sw = (key->addr_w <= 5u) ? kD3dToMtlAddr[key->addr_w] : 2u;

    bs_core_sampler_desc_t sd;
    (void)bs_mem_zero(c->host_mem, &sd, sizeof(sd));
    sd.min_mag_linear = min_lin | (mip_mode << 1) | ((aniso & 0xFu) << 4) |
                        (1u << 12) | (mag_lin << 13) | BS_CORE_SMP_EXACT_LOD_BIT;
    sd.addr_clamp     = 0x80000000u | 0x40000000u | 0x20000000u |
                        (su & 0xFu) | ((sv & 0xFu) << 4) | ((sw & 0xFu) << 8) | (bc << 12);
    sd.lod_min        = (float)key->max_mip_level;
    sd.lod_max        = 1000.0f;
    (void)bs_mem_copy(c->host_mem, &sd.lod_bias, sizeof(sd.lod_bias),
                      &key->lod_bias_bits, sizeof(sd.lod_bias));

    bs_smp_id sid = c->res_svc->vt->create_smp(c->res_svc->res, &sd);
    if (!BS_SMP_ID_IS_VALID(sid)) return inv;

    bs_lock_lock(&pc->lock);
    if (pc->smp_cnt >= pc->smp_cap) {
        uint32_t ncap = pc->smp_cap * 2u;
        d3d8_smp_ent_t *ns = (d3d8_smp_ent_t *)bs_mem_host_calloc(c->host_mem, ncap, sizeof(*ns));
        if (!ns) {
            bs_lock_unlock(&pc->lock);
            c->res_svc->vt->destroy_smp(c->res_svc->res, sid, p_d3d8_retire_serial(c));
            return inv;
        }
        (void)bs_mem_copy(c->host_mem, ns, (size_t)ncap * sizeof(*ns),
                          pc->smps, (size_t)pc->smp_cnt * sizeof(*ns));
        bs_mem_host_free(c->host_mem, pc->smps);
        pc->smps    = ns;
        pc->smp_cap = ncap;
    }
    pc->smps[pc->smp_cnt].hash = h;
    pc->smps[pc->smp_cnt].key  = *key;
    pc->smps[pc->smp_cnt].smp  = sid;
    pc->smp_cnt++;
    bs_lock_unlock(&pc->lock);
    return sid;
}

bs_cpso_id p_d3d8_pipe_get_fan_cpso(const p_d3d8_pipe_cache_t *pc) {
    bs_cpso_id inv = { 0ull };
    return pc ? pc->fan_cpso : inv;
}

int p_d3d8_svc_get_pipe_stats(const p_d3d8_dev_t *dev, p_d3d8_pipe_stats_t *out) {
    if (!dev || !dev->ctx || !dev->pipes || !out) return P_D3D8_ERR_INVALID;
    p_d3d8_ctx_t        *c  = dev->ctx;
    p_d3d8_pipe_cache_t *pc = dev->pipes;
    (void)bs_mem_zero(c->host_mem, out, sizeof(*out));
    c->pso_svc->vt->flush_compiles(c->pso_svc->shader);
    (void)c->pso_svc->vt->drain_compiled(c->pso_svc->shader);
    out->ffp_lib_ready   = c->shader_svc->vt->is_lib_ready(c->shader_svc->shader, pc->ffp_lib) ? 1u : 0u;
    out->clear_lib_ready = c->shader_svc->vt->is_lib_ready(c->shader_svc->shader, pc->clear_lib) ? 1u : 0u;
    out->fan_cpso_ready  = c->pso_svc->vt->is_cpso_ready(c->pso_svc->shader, pc->fan_cpso) ? 1u : 0u;
    bs_lock_lock(&pc->lock);
    out->pso_cached = pc->pso_cnt;
    out->ds_cached  = pc->ds_cnt;
    out->smp_cached = pc->smp_cnt;
    bs_lock_unlock(&pc->lock);
    p_d3d8_shader_get_counts(dev->shaders, &out->vs_live, &out->ps_live);
    if (dev->bind) {
        bs_tongs_layout_plan_t lp;
        bs_tongs_stats_t       ts;
        p_d3d8_bind_get_layout(dev->bind, &lp, nullptr);
        p_d3d8_bind_get_stats(dev->bind, &ts);
        out->tongs_argbuf_slots      = lp.total_slots;
        out->tongs_argbuf_bytes      = lp.total_bytes;
        out->tongs_ring_allocs       = ts.ring_allocs;
        out->tongs_pass_cache_hits   = ts.pass_cache_hits;
        out->tongs_pass_cache_misses = ts.pass_cache_misses;
    }
    return P_D3D8_OK;
}

int p_d3d8_svc_warmup_pipeline(p_d3d8_dev_t *dev, const p_d3d8_pipe_warmup_t *desc) {
    if (!dev || !dev->ctx || !dev->pipes || !desc) return P_D3D8_ERR_INVALID;
    const p_d3d8_fmt_info_t *cf = p_d3d8_fmt_lookup(desc->color_fmt);
    if (!cf) return P_D3D8_ERR_INVALID;
    const p_d3d8_fmt_info_t *df = desc->depth_fmt ? p_d3d8_fmt_lookup(desc->depth_fmt) : nullptr;
    if (desc->depth_fmt && !df) return P_D3D8_ERR_INVALID;

    p_d3d8_pso_key_t pk;
    (void)bs_mem_zero(dev->ctx->host_mem, &pk, sizeof(pk));
    pk.kind             = (uint8_t)desc->kind;
    pk.color_mtl_fmt    = cf->mtl_fmt;
    pk.depth_mtl_fmt    = df ? df->mtl_fmt : 0u;
    pk.sample_count     = desc->sample_count ? (uint8_t)desc->sample_count : 1u;
    pk.blend_enable     = desc->blend_enable ? 1u : 0u;
    pk.src_blend        = desc->src_blend ? (uint8_t)desc->src_blend : 2u;
    pk.dst_blend        = desc->dst_blend ? (uint8_t)desc->dst_blend : 1u;
    pk.blend_op         = desc->blend_op ? (uint8_t)desc->blend_op : 1u;
    pk.color_write_mask = (uint8_t)(desc->color_write_mask & 0xFu);
    if (desc->kind <= P_D3D8_PIPE_VS_PS_PROG) {
        pk.has_spec      = 1u;
        pk.texcoords     = (uint8_t)(desc->active_stages <= 8u ? desc->active_stages : 8u);
        pk.active_stages = pk.texcoords;
        pk.alpha_func    = (uint8_t)desc->alpha_func;
        for (uint32_t i = 0u; i < pk.active_stages; i++) {
            pk.stage_color[i] = 4u | (2u << 8) | (1u << 16); /* MODULATE(TEX, CURRENT) */
            pk.stage_alpha[i] = 2u | (2u << 8);              /* SELECTARG1(TEX) */
            pk.stage_extra[i] = (1u << 8) | (2u << 20);      /* 2D, 2 coords */
        }
    }
    bs_pso_id pid = p_d3d8_pipe_get_pso(dev->pipes, &pk);
    if (!BS_PSO_ID_IS_VALID(pid)) return P_D3D8_ERR_GPU;

    p_d3d8_ds_key_t dk;
    (void)bs_mem_zero(dev->ctx->host_mem, &dk, sizeof(dk));
    dk.z_enable = desc->z_enable ? 1u : 0u;
    dk.z_write  = desc->z_write ? 1u : 0u;
    dk.z_func   = desc->z_func ? (uint8_t)desc->z_func : 4u; /* LESSEQUAL */
    bs_ds_id dsid = p_d3d8_pipe_get_ds(dev->pipes, &dk);
    if (!BS_DS_ID_IS_VALID(dsid)) return P_D3D8_ERR_GPU;

    p_d3d8_smp_key_t sk;
    (void)bs_mem_zero(dev->ctx->host_mem, &sk, sizeof(sk));
    sk.min_filter = desc->min_filter ? (uint8_t)desc->min_filter : 2u;
    sk.mag_filter = desc->mag_filter ? (uint8_t)desc->mag_filter : 2u;
    sk.mip_filter = (uint8_t)desc->mip_filter;
    sk.addr_u     = desc->addr_u ? (uint8_t)desc->addr_u : 1u;
    sk.addr_v     = desc->addr_v ? (uint8_t)desc->addr_v : 1u;
    sk.addr_w     = 1u;
    sk.max_aniso  = desc->max_aniso ? (uint8_t)desc->max_aniso : 1u;
    bs_smp_id sid = p_d3d8_pipe_get_smp(dev->pipes, &sk);
    if (!BS_SMP_ID_IS_VALID(sid)) return P_D3D8_ERR_GPU;

    dev->ctx->pso_svc->vt->flush_compiles(dev->ctx->pso_svc->shader);
    (void)dev->ctx->pso_svc->vt->drain_compiled(dev->ctx->pso_svc->shader);
    return dev->ctx->pso_svc->vt->is_pso_ready(dev->ctx->pso_svc->shader, pid)
               ? P_D3D8_OK : P_D3D8_ERR_GPU;
}
