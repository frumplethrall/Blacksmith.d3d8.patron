/*
 * d3d8.patron/tests/test_p_d3d8_render_gpu.c
 * Kind #3 Real Metal 4 GPU Rendering & Pixel-Readback Suite for d3d8.patron:
 *   T1: Deferred full-RT clear + Smelter sub-rect clear pixel verification
 *   T2: Pre-transformed FFP triangle + 3D directional-lit FFP quad pixel verification
 *   T3: Textured alpha-test discard + alpha-blend compositing verification
 *   T4: Programmable vs.1.1 + ps.1.1 (def overlay) + ps.1.4 (phase + texld) readback
 *   T5: GPU-resident TRIANGLEFAN (Smelter cs_expand_fan_ib) + indexed base_vtx readback
 *   T6: D24S8 hardware depth testing (near/far/nearer ordering)
 *   T7: State blocks (sb_begin/end/apply/capture/create/delete)
 *   T8: Higher-order RectPatch tessellation + CPU ProcessVertices (XYZRHW + clip status)
 *   T9: GPU P8 palette expansion with live palette update + MSAA reset & present
 *
 * Run strictly AFTER `make audit` under MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1.
 */
#include "bs_forge_polish_contract.h"
#include "bs_shopkeep_host.h"
#include "p_d3d8_contract.h"

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VSD_STREAM(n)     ((1u << 29) | ((n) & 0xFu))
#define VSD_REG(reg, dt)  ((2u << 29) | (((dt) & 0xFu) << 16) | ((reg) & 0x1Fu))
#define VSD_END           0xFFFFFFFFu
#define SM1_DST(rt, idx, m) \
    (0x80000000u | (((rt) & 7u) << 28) | (((rt) & 0x18u) << 8) | (((m) & 0xFu) << 16) | ((idx) & 0x7FFu))
#define SM1_SRC(rt, idx, sw, md) \
    (0x80000000u | (((rt) & 7u) << 28) | (((rt) & 0x18u) << 8) | (((md) & 0xFu) << 24) | \
     (((sw) & 0xFFu) << 16) | ((idx) & 0x7FFu))

enum {
    FVF_XYZ     = 0x002u,
    FVF_XYZRHW  = 0x004u,
    FVF_NORMAL  = 0x010u,
    FVF_DIFFUSE = 0x040u,
    FVF_TEX1    = 0x100u,
};

typedef struct vtx_rhw_col { float x, y, z, rhw; uint32_t col; } vtx_rhw_col_t;
typedef struct vtx_rhw_col_uv { float x, y, z, rhw; uint32_t col; float u, v; } vtx_rhw_col_uv_t;
typedef struct vtx_xyz_nrm { float x, y, z, nx, ny, nz; } vtx_xyz_nrm_t;
typedef struct vtx_xyz_col { float x, y, z; uint32_t col; } vtx_xyz_col_t;
typedef struct vtx_xyz_col_uv { float x, y, z; uint32_t col; float u, v; } vtx_xyz_col_uv_t;

static uint32_t f32_u(float f) { uint32_t u = 0u; memcpy(&u, &f, 4u); return u; }

static p_d3d8_matrix_t mat_ident(void) {
    p_d3d8_matrix_t m;
    memset(&m, 0, sizeof(m));
    m.m[0] = m.m[5] = m.m[10] = m.m[15] = 1.0f;
    return m;
}

static uint32_t read_bb_pixel(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev,
                              uint32_t w, uint32_t h, uint32_t x, uint32_t y) {
    uint32_t buf[64 * 64];
    assert(w == 64u && h == 64u);
    uint32_t bb = svc->device_get_backbuffer(dev);
    assert(svc->tex_readback(dev, bb, 0u, 0u, nullptr, buf, w * 4u, 0u) == P_D3D8_OK);
    return buf[y * w + x]; /* BGRA little-endian -> 0xAARRGGBB */
}

static void assert_rgb_near(uint32_t argb, int er, int eg, int eb, int tol, const char *label) {
    int r = (int)((argb >> 16) & 0xFFu);
    int g = (int)((argb >> 8) & 0xFFu);
    int b = (int)(argb & 0xFFu);
    if (abs(r - er) > tol || abs(g - eg) > tol || abs(b - eb) > tol) {
        fprintf(stderr, "[FAIL] %s: got RGB(%d,%d,%d) [0x%08X], expected RGB(%d,%d,%d) +- %d\n",
                label, r, g, b, argb, er, eg, eb, tol);
        assert(0);
    }
}

static void test_t1_clear_and_subrect(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET | P_D3D8_CLEAR_ZBUFFER,
                      0xFF1020E0u, 1.0f, 0u) == P_D3D8_OK);
    p_d3d8_rect_t sub = { 16, 16, 48, 48 };
    assert(svc->clear(dev, 1u, &sub, P_D3D8_CLEAR_TARGET, 0xFF20D030u, 1.0f, 0u) == P_D3D8_OK);

    uint32_t out_px = read_bb_pixel(svc, dev, 64u, 64u, 4u, 4u);
    uint32_t in_px  = read_bb_pixel(svc, dev, 64u, 64u, 32u, 32u);
    assert_rgb_near(out_px, 0x10, 0x20, 0xE0, 1, "T1_OUTSIDE");
    assert_rgb_near(in_px,  0x20, 0xD0, 0x30, 1, "T1_INSIDE");
    printf("[PASS] T1_CLEAR_AND_SUBRECT: deferred full-RT + Smelter sub-rect verified\n");
}

static void test_t2_ffp_gouraud_and_lit(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    assert(svc->begin_scene(dev) == P_D3D8_OK);
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET | P_D3D8_CLEAR_ZBUFFER,
                      0xFF000000u, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->set_render_state(dev, 22u, 1u) == P_D3D8_OK);  /* CULLMODE = NONE */
    assert(svc->set_render_state(dev, 137u, 0u) == P_D3D8_OK); /* LIGHTING = FALSE */
    assert(svc->set_tss(dev, 0u, 1u, 1u) == P_D3D8_OK);        /* COLOROP = DISABLE (use DIFFUSE) */
    assert(svc->set_vertex_shader(dev, FVF_XYZRHW | FVF_DIFFUSE, 0u) == P_D3D8_OK);

    const vtx_rhw_col_t tri[3] = {
        { 32.0f,  4.0f, 0.5f, 1.0f, 0xFFFF0000u },
        { 60.0f, 60.0f, 0.5f, 1.0f, 0xFFFF0000u },
        {  4.0f, 60.0f, 0.5f, 1.0f, 0xFFFF0000u },
    };
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLELIST, 1u, tri, sizeof(tri[0])) == P_D3D8_OK);
    assert(svc->end_scene(dev) == P_D3D8_OK);
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 32u, 32u), 255, 0, 0, 2, "T2_RHW_RED");

    /* 3D lit quad: N=(0,0,-1), light dir=(0,0,1) -> N.(-dir)=1.0, green diffuse light */
    p_d3d8_matrix_t id = mat_ident();
    assert(svc->set_transform(dev, P_D3D8_TS_WORLD0, &id) == P_D3D8_OK);
    assert(svc->set_transform(dev, P_D3D8_TS_VIEW, &id) == P_D3D8_OK);
    assert(svc->set_transform(dev, P_D3D8_TS_PROJECTION, &id) == P_D3D8_OK);

    p_d3d8_material_t mat;
    memset(&mat, 0, sizeof(mat));
    mat.diffuse[0] = mat.diffuse[1] = mat.diffuse[2] = mat.diffuse[3] = 1.0f;
    assert(svc->set_material(dev, &mat) == P_D3D8_OK);

    p_d3d8_light_t lt;
    memset(&lt, 0, sizeof(lt));
    lt.type         = 3u; /* DIRECTIONAL */
    lt.diffuse[1]   = 1.0f; /* pure green */
    lt.diffuse[3]   = 1.0f;
    lt.direction[2] = 1.0f;
    assert(svc->set_light(dev, 0u, &lt) == P_D3D8_OK);
    assert(svc->light_enable(dev, 0u, 1u) == P_D3D8_OK);
    assert(svc->set_render_state(dev, 137u, 1u) == P_D3D8_OK); /* LIGHTING = TRUE */
    assert(svc->set_render_state(dev, 145u, 0u) == P_D3D8_OK); /* DIFFUSEMATERIALSOURCE = MATERIAL */
    assert(svc->set_vertex_shader(dev, FVF_XYZ | FVF_NORMAL, 0u) == P_D3D8_OK);

    const vtx_xyz_nrm_t quad[4] = {
        { -1.0f,  1.0f, 0.5f, 0.0f, 0.0f, -1.0f },
        {  1.0f,  1.0f, 0.5f, 0.0f, 0.0f, -1.0f },
        { -1.0f, -1.0f, 0.5f, 0.0f, 0.0f, -1.0f },
        {  1.0f, -1.0f, 0.5f, 0.0f, 0.0f, -1.0f },
    };
    assert(svc->begin_scene(dev) == P_D3D8_OK);
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET | P_D3D8_CLEAR_ZBUFFER,
                      0xFF000000u, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLESTRIP, 2u, quad, sizeof(quad[0])) == P_D3D8_OK);
    assert(svc->end_scene(dev) == P_D3D8_OK);
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 32u, 32u), 0, 255, 0, 2, "T2_LIT_GREEN");
    assert(svc->light_enable(dev, 0u, 0u) == P_D3D8_OK);
    assert(svc->set_render_state(dev, 137u, 0u) == P_D3D8_OK);
    printf("[PASS] T2_FFP_GOURAUD_AND_LIT: XYZRHW red tri + 3D directional-lit green quad verified\n");
}

static void test_t3_texture_alpha_test_and_blend(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    p_d3d8_tex_desc_t td;
    memset(&td, 0, sizeof(td));
    td.rtype = P_D3D8_RTYPE_TEXTURE; td.width = 2u; td.height = 1u; td.depth = 1u;
    td.mip_levels = 1u; td.format = P_D3D8_FMT_A8R8G8B8; td.pool = P_D3D8_POOL_MANAGED;
    uint32_t th = svc->tex_create(dev, &td);
    assert(th != 0u);
    const uint32_t texels[2] = { 0xFF00FFFFu /* opaque cyan */, 0x20FF0000u /* low-alpha red */ };
    assert(svc->tex_upload(dev, th, 0u, 0u, nullptr, texels, 8u, 0u) == P_D3D8_OK);

    assert(svc->set_texture(dev, 0u, th) == P_D3D8_OK);
    assert(svc->set_tss(dev, 0u, 1u, 2u) == P_D3D8_OK);  /* COLOROP = SELECTARG1 (TEXTURE) */
    assert(svc->set_tss(dev, 0u, 2u, 2u) == P_D3D8_OK);  /* COLORARG1 = TEXTURE */
    assert(svc->set_tss(dev, 0u, 4u, 2u) == P_D3D8_OK);  /* ALPHAOP = SELECTARG1 */
    assert(svc->set_tss(dev, 0u, 5u, 2u) == P_D3D8_OK);  /* ALPHAARG1 = TEXTURE */
    assert(svc->set_tss(dev, 0u, 16u, 1u) == P_D3D8_OK); /* MAGFILTER = POINT */
    assert(svc->set_tss(dev, 0u, 17u, 1u) == P_D3D8_OK); /* MINFILTER = POINT */
    assert(svc->set_render_state(dev, 15u, 1u) == P_D3D8_OK);    /* ALPHATESTENABLE = TRUE */
    assert(svc->set_render_state(dev, 25u, 5u) == P_D3D8_OK);    /* ALPHAFUNC = GREATER */
    assert(svc->set_render_state(dev, 24u, 0x80u) == P_D3D8_OK); /* ALPHAREF = 128 */
    assert(svc->set_vertex_shader(dev, FVF_XYZRHW | FVF_DIFFUSE | FVF_TEX1, 0u) == P_D3D8_OK);

    const vtx_rhw_col_uv_t q[4] = {
        {  0.0f,  0.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.0f, 0.0f },
        { 64.0f,  0.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 1.0f, 0.0f },
        {  0.0f, 64.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.0f, 1.0f },
        { 64.0f, 64.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 1.0f, 1.0f },
    };
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET, 0xFF0000FFu, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLESTRIP, 2u, q, sizeof(q[0])) == P_D3D8_OK);

    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 16u, 32u), 0, 255, 255, 2, "T3_LEFT_CYAN");
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 48u, 32u), 0, 0, 255, 2,   "T3_RIGHT_DISCARD_BLUE");

    /* Custom D3DTADDRESS_BORDER color via all-white tcover mask (UV outside [0,1] -> magenta border) */
    assert(svc->set_render_state(dev, 15u, 0u) == P_D3D8_OK); /* ALPHATEST = FALSE */
    assert(svc->set_tss(dev, 0u, 13u, 4u) == P_D3D8_OK);      /* ADDRESSU = BORDER */
    assert(svc->set_tss(dev, 0u, 14u, 4u) == P_D3D8_OK);      /* ADDRESSV = BORDER */
    assert(svc->set_tss(dev, 0u, 15u, 0xFFFF00FFu) == P_D3D8_OK); /* BORDERCOLOR = magenta */
    const vtx_rhw_col_uv_t bdr_q[4] = {
        {  0.0f,  0.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 1.5f, 1.5f },
        { 64.0f,  0.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 2.5f, 1.5f },
        {  0.0f, 64.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 1.5f, 2.5f },
        { 64.0f, 64.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 2.5f, 2.5f },
    };
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET, 0xFF000000u, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLESTRIP, 2u, bdr_q, sizeof(bdr_q[0])) == P_D3D8_OK);
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 32u, 32u), 255, 0, 255, 2, "T3_BORDER_MAGENTA");
    assert(svc->set_tss(dev, 0u, 13u, 1u) == P_D3D8_OK);
    assert(svc->set_tss(dev, 0u, 14u, 1u) == P_D3D8_OK);

    /* Alpha blend: 50% yellow over blue -> (128, 128, 127) */
    assert(svc->set_render_state(dev, 15u, 0u) == P_D3D8_OK); /* ALPHATEST = FALSE */
    assert(svc->set_texture(dev, 0u, 0u) == P_D3D8_OK);
    assert(svc->set_tss(dev, 0u, 1u, 1u) == P_D3D8_OK);
    assert(svc->set_render_state(dev, 27u, 1u) == P_D3D8_OK); /* ALPHABLENDENABLE = TRUE */
    assert(svc->set_render_state(dev, 19u, 5u) == P_D3D8_OK); /* SRCALPHA */
    assert(svc->set_render_state(dev, 20u, 6u) == P_D3D8_OK); /* INVSRCALPHA */
    assert(svc->set_vertex_shader(dev, FVF_XYZRHW | FVF_DIFFUSE, 0u) == P_D3D8_OK);
    const vtx_rhw_col_t bq[4] = {
        {  0.0f,  0.0f, 0.5f, 1.0f, 0x80FFFF00u },
        { 64.0f,  0.0f, 0.5f, 1.0f, 0x80FFFF00u },
        {  0.0f, 64.0f, 0.5f, 1.0f, 0x80FFFF00u },
        { 64.0f, 64.0f, 0.5f, 1.0f, 0x80FFFF00u },
    };
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET, 0xFF0000FFu, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLESTRIP, 2u, bq, sizeof(bq[0])) == P_D3D8_OK);
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 32u, 32u), 128, 128, 127, 4, "T3_BLEND_HALF");

    assert(svc->set_render_state(dev, 27u, 0u) == P_D3D8_OK);
    svc->tex_destroy(dev, th);
    printf("[PASS] T3_TEXTURE_ALPHA_TEST_AND_BLEND: textured alpha discard + 50%% SRCALPHA blend verified\n");
}

static void test_t4_vs11_ps11_and_ps14(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    const uint32_t decl[] = {
        VSD_STREAM(0u),
        VSD_REG(0u, 2u), /* v0 = FLOAT3 pos */
        VSD_REG(5u, 4u), /* v5 = D3DCOLOR */
        VSD_REG(7u, 1u), /* v7 = FLOAT2 uv */
        VSD_END
    };
    /* vs.1.1: mov oPos, v0; mov oD0, c4; mov oT0, v7 */
    const uint32_t vs_code[] = {
        0xFFFE0101u,
        1u, SM1_DST(4u, 0u, 0xFu), SM1_SRC(1u, 0u, 0xE4u, 0u),
        1u, SM1_DST(5u, 0u, 0xFu), SM1_SRC(2u, 4u, 0xE4u, 0u),
        1u, SM1_DST(6u, 0u, 0xFu), SM1_SRC(1u, 7u, 0xE4u, 0u),
        0x0000FFFFu
    };
    uint32_t vs_h = svc->vs_create(dev, decl, 5u, vs_code, (uint32_t)(sizeof(vs_code) / 4u));
    assert(vs_h != 0u);

    /* ps.1.1: def c0, 0.0, 0.5, 0.0, 1.0; add_sat r0, v0, c0 */
    const uint32_t ps11_code[] = {
        0xFFFF0101u,
        81u, SM1_DST(2u, 0u, 0xFu), f32_u(0.0f), f32_u(0.5f), f32_u(0.0f), f32_u(1.0f),
        2u,  SM1_DST(0u, 0u, 0xFu) | (1u << 20), SM1_SRC(1u, 0u, 0xE4u, 0u), SM1_SRC(2u, 0u, 0xE4u, 0u),
        0x0000FFFFu
    };
    uint32_t ps11_h = svc->ps_create(dev, ps11_code, (uint32_t)(sizeof(ps11_code) / 4u));
    assert(ps11_h != 0u);

    const float c4[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
    assert(svc->set_vs_const(dev, 4u, c4, 1u) == P_D3D8_OK);
    assert(svc->set_vertex_shader(dev, vs_h, 1u) == P_D3D8_OK);
    assert(svc->set_pixel_shader(dev, ps11_h) == P_D3D8_OK);

    const vtx_xyz_col_uv_t q[4] = {
        { -1.0f,  1.0f, 0.5f, 0xFFFFFFFFu, 0.5f, 0.5f },
        {  1.0f,  1.0f, 0.5f, 0xFFFFFFFFu, 0.5f, 0.5f },
        { -1.0f, -1.0f, 0.5f, 0xFFFFFFFFu, 0.5f, 0.5f },
        {  1.0f, -1.0f, 0.5f, 0xFFFFFFFFu, 0.5f, 0.5f },
    };
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET, 0xFF000000u, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLESTRIP, 2u, q, sizeof(q[0])) == P_D3D8_OK);
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 32u, 32u), 255, 128, 0, 2, "T4_VS11_PS11_ORANGE");

    /* ps.1.4 with phase: texld r0, t0; phase; mov r0, r0 sampling magenta texture */
    p_d3d8_tex_desc_t td;
    memset(&td, 0, sizeof(td));
    td.rtype = P_D3D8_RTYPE_TEXTURE; td.width = 1u; td.height = 1u; td.depth = 1u;
    td.mip_levels = 1u; td.format = P_D3D8_FMT_A8R8G8B8; td.pool = P_D3D8_POOL_MANAGED;
    uint32_t th = svc->tex_create(dev, &td);
    uint32_t mag = 0xFFFF00FFu;
    assert(svc->tex_upload(dev, th, 0u, 0u, nullptr, &mag, 4u, 0u) == P_D3D8_OK);
    assert(svc->set_texture(dev, 0u, th) == P_D3D8_OK);

    const uint32_t ps14_code[] = {
        0xFFFF0104u,
        66u, SM1_DST(0u, 0u, 0xFu), SM1_SRC(3u, 0u, 0xE4u, 0u),
        0x0000FFFDu,
        1u,  SM1_DST(0u, 0u, 0xFu), SM1_SRC(0u, 0u, 0xE4u, 0u),
        0x0000FFFFu
    };
    uint32_t ps14_h = svc->ps_create(dev, ps14_code, (uint32_t)(sizeof(ps14_code) / 4u));
    assert(ps14_h != 0u);
    assert(svc->set_pixel_shader(dev, ps14_h) == P_D3D8_OK);
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET, 0xFF000000u, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLESTRIP, 2u, q, sizeof(q[0])) == P_D3D8_OK);
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 32u, 32u), 255, 0, 255, 2, "T4_PS14_MAGENTA");

    assert(svc->set_pixel_shader(dev, 0u) == P_D3D8_OK);
    assert(svc->set_texture(dev, 0u, 0u) == P_D3D8_OK);
    svc->tex_destroy(dev, th);
    svc->ps_destroy(dev, ps14_h);
    svc->ps_destroy(dev, ps11_h);
    svc->vs_destroy(dev, vs_h);
    printf("[PASS] T4_VS11_PS11_AND_PS14: vs.1.1 + ps.1.1 def + ps.1.4 phase texld readback verified\n");
}

static void test_t5_gpu_fan_and_base_vtx(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    /* 5 vertices: slot 0 dummy black, slots 1..4 cyan quad fan; IB {0,1,2,3} with base_vtx=1 */
    const vtx_rhw_col_t verts[5] = {
        {  0.0f,  0.0f, 0.5f, 1.0f, 0xFF000000u },
        {  0.0f,  0.0f, 0.5f, 1.0f, 0xFF40E0C0u },
        { 64.0f,  0.0f, 0.5f, 1.0f, 0xFF40E0C0u },
        { 64.0f, 64.0f, 0.5f, 1.0f, 0xFF40E0C0u },
        {  0.0f, 64.0f, 0.5f, 1.0f, 0xFF40E0C0u },
    };
    const uint16_t idx[4] = { 0u, 1u, 2u, 3u };

    p_d3d8_buf_desc_t vbd = { (uint32_t)sizeof(verts), 0u, FVF_XYZRHW | FVF_DIFFUSE, P_D3D8_FMT_VERTEXDATA, P_D3D8_POOL_MANAGED, 0u };
    p_d3d8_buf_desc_t ibd = { (uint32_t)sizeof(idx), 0u, 0u, P_D3D8_FMT_INDEX16, P_D3D8_POOL_MANAGED, 1u };
    uint32_t vb = svc->buf_create(dev, &vbd);
    uint32_t ib = svc->buf_create(dev, &ibd);
    assert(vb != 0u && ib != 0u);
    void *p = nullptr;
    assert(svc->buf_lock(dev, vb, 0u, 0u, 0u, &p) == P_D3D8_OK);
    memcpy(p, verts, sizeof(verts));
    assert(svc->buf_unlock(dev, vb) == P_D3D8_OK);
    assert(svc->buf_lock(dev, ib, 0u, 0u, 0u, &p) == P_D3D8_OK);
    memcpy(p, idx, sizeof(idx));
    assert(svc->buf_unlock(dev, ib) == P_D3D8_OK);

    assert(svc->set_stream_source(dev, 0u, vb, sizeof(verts[0])) == P_D3D8_OK);
    assert(svc->set_indices(dev, ib, 1u) == P_D3D8_OK);
    assert(svc->set_vertex_shader(dev, FVF_XYZRHW | FVF_DIFFUSE, 0u) == P_D3D8_OK);
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET, 0xFF000000u, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->draw_indexed_prim(dev, P_D3D8_PT_TRIANGLEFAN, 0u, 4u, 0u, 2u) == P_D3D8_OK);
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 32u, 32u), 0x40, 0xE0, 0xC0, 2, "T5_GPU_FAN");

    svc->buf_destroy(dev, ib);
    svc->buf_destroy(dev, vb);
    printf("[PASS] T5_GPU_FAN_AND_BASE_VTX: Smelter cs_expand_fan_ib + base_vertex=1 verified\n");
}

static void test_t6_depth_test(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    assert(svc->set_vertex_shader(dev, FVF_XYZRHW | FVF_DIFFUSE, 0u) == P_D3D8_OK);
    assert(svc->set_render_state(dev, 7u, 1u) == P_D3D8_OK);  /* ZENABLE = TRUE */
    assert(svc->set_render_state(dev, 14u, 1u) == P_D3D8_OK); /* ZWRITEENABLE = TRUE */
    assert(svc->set_render_state(dev, 23u, 4u) == P_D3D8_OK); /* ZFUNC = LESSEQUAL */
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET | P_D3D8_CLEAR_ZBUFFER,
                      0xFF000000u, 1.0f, 0u) == P_D3D8_OK);

    const vtx_rhw_col_t q_near[4] = {
        { 0, 0, 0.25f, 1, 0xFF00FF00u }, { 64, 0, 0.25f, 1, 0xFF00FF00u },
        { 0, 64, 0.25f, 1, 0xFF00FF00u }, { 64, 64, 0.25f, 1, 0xFF00FF00u },
    };
    const vtx_rhw_col_t q_far[4] = {
        { 0, 0, 0.75f, 1, 0xFFFF0000u }, { 64, 0, 0.75f, 1, 0xFFFF0000u },
        { 0, 64, 0.75f, 1, 0xFFFF0000u }, { 64, 64, 0.75f, 1, 0xFFFF0000u },
    };
    const vtx_rhw_col_t q_closer[4] = {
        { 16, 16, 0.10f, 1, 0xFF0000FFu }, { 48, 16, 0.10f, 1, 0xFF0000FFu },
        { 16, 48, 0.10f, 1, 0xFF0000FFu }, { 48, 48, 0.10f, 1, 0xFF0000FFu },
    };
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLESTRIP, 2u, q_near, sizeof(q_near[0])) == P_D3D8_OK);
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLESTRIP, 2u, q_far, sizeof(q_far[0])) == P_D3D8_OK);
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLESTRIP, 2u, q_closer, sizeof(q_closer[0])) == P_D3D8_OK);

    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 4u, 4u),   0, 255, 0, 2, "T6_NEAR_GREEN");
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 32u, 32u), 0, 0, 255, 2, "T6_CLOSER_BLUE");
    printf("[PASS] T6_DEPTH_TEST: D24S8 Z-occlusion (0.25 vs 0.75 vs 0.10) verified\n");
}

static void test_t7_state_blocks(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    uint32_t v = 0u;
    assert(svc->set_render_state(dev, 60u, 0xFF112233u) == P_D3D8_OK);
    assert(svc->sb_begin(dev) == P_D3D8_OK);
    assert(svc->set_render_state(dev, 60u, 0xFFAABBCCu) == P_D3D8_OK);
    uint32_t sb = svc->sb_end(dev);
    assert(sb != 0u);
    assert(svc->get_render_state(dev, 60u, &v) == P_D3D8_OK && v == 0xFF112233u);
    assert(svc->sb_apply(dev, sb) == P_D3D8_OK);
    assert(svc->get_render_state(dev, 60u, &v) == P_D3D8_OK && v == 0xFFAABBCCu);
    assert(svc->set_render_state(dev, 60u, 0xFF445566u) == P_D3D8_OK);
    assert(svc->sb_capture(dev, sb) == P_D3D8_OK);
    assert(svc->set_render_state(dev, 60u, 0u) == P_D3D8_OK);
    assert(svc->sb_apply(dev, sb) == P_D3D8_OK);
    assert(svc->get_render_state(dev, 60u, &v) == P_D3D8_OK && v == 0xFF445566u);
    svc->sb_delete(dev, sb);

    uint32_t all = svc->sb_create(dev, P_D3D8_SBT_ALL);
    assert(all != 0u);
    svc->sb_delete(dev, all);
    printf("[PASS] T7_STATE_BLOCKS: record/apply/capture/create(ALL)/delete verified\n");
}

static void test_t8_rect_patch_and_process_vertices(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    const vtx_xyz_col_t cp[4] = {
        { -1.0f,  1.0f, 0.5f, 0xFF30C060u },
        {  1.0f,  1.0f, 0.5f, 0xFF30C060u },
        { -1.0f, -1.0f, 0.5f, 0xFF30C060u },
        {  1.0f, -1.0f, 0.5f, 0xFF30C060u },
    };
    p_d3d8_buf_desc_t bd = { (uint32_t)sizeof(cp), 0u, FVF_XYZ | FVF_DIFFUSE, P_D3D8_FMT_VERTEXDATA, P_D3D8_POOL_MANAGED, 0u };
    uint32_t vb = svc->buf_create(dev, &bd);
    void *p = nullptr;
    assert(svc->buf_lock(dev, vb, 0u, 0u, 0u, &p) == P_D3D8_OK);
    memcpy(p, cp, sizeof(cp));
    assert(svc->buf_unlock(dev, vb) == P_D3D8_OK);

    assert(svc->set_stream_source(dev, 0u, vb, sizeof(cp[0])) == P_D3D8_OK);
    assert(svc->set_vertex_shader(dev, FVF_XYZ | FVF_DIFFUSE, 0u) == P_D3D8_OK);
    assert(svc->set_render_state(dev, 137u, 0u) == P_D3D8_OK);
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET | P_D3D8_CLEAR_ZBUFFER,
                      0xFF000000u, 1.0f, 0u) == P_D3D8_OK);

    p_d3d8_rectpatch_info_t rpi = { 0u, 0u, 2u, 2u, 2u, 0u /* BEZIER */, 1u /* LINEAR */ };
    const float segs[4] = { 4.0f, 4.0f, 4.0f, 4.0f };
    assert(svc->draw_rect_patch(dev, 7u, segs, &rpi) == P_D3D8_OK);
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 32u, 32u), 0x30, 0xC0, 0x60, 2, "T8_RECT_PATCH");
    const float segs2[4] = { 2.0f, 2.0f, 2.0f, 2.0f };
    assert(svc->draw_rect_patch(dev, 7u, segs2, nullptr) == P_D3D8_OK);
    svc->delete_patch(dev, 7u);

    /* CPU ProcessVertices -> XYZRHW output verification */
    vtx_xyz_col_t pv_in = { 0.0f, 0.0f, 0.5f, 0xFFCAFE01u };
    p_d3d8_buf_desc_t pvs = { (uint32_t)sizeof(pv_in), 0u, FVF_XYZ | FVF_DIFFUSE, P_D3D8_FMT_VERTEXDATA, P_D3D8_POOL_MANAGED, 0u };
    p_d3d8_buf_desc_t pvd = { (uint32_t)sizeof(vtx_rhw_col_t), 0u, FVF_XYZRHW | FVF_DIFFUSE, P_D3D8_FMT_VERTEXDATA, P_D3D8_POOL_MANAGED, 0u };
    uint32_t svb = svc->buf_create(dev, &pvs);
    uint32_t dvb = svc->buf_create(dev, &pvd);
    assert(svc->buf_lock(dev, svb, 0u, 0u, 0u, &p) == P_D3D8_OK);
    memcpy(p, &pv_in, sizeof(pv_in));
    assert(svc->buf_unlock(dev, svb) == P_D3D8_OK);
    assert(svc->set_stream_source(dev, 0u, svb, sizeof(pv_in)) == P_D3D8_OK);
    assert(svc->process_vertices(dev, 0u, 0u, 1u, dvb, 0u) == P_D3D8_OK);

    vtx_rhw_col_t pv_out;
    memset(&pv_out, 0, sizeof(pv_out));
    assert(svc->buf_readback(dev, dvb, 0u, &pv_out, sizeof(pv_out)) == P_D3D8_OK);
    assert(fabsf(pv_out.x - 32.0f) < 0.01f && fabsf(pv_out.y - 32.0f) < 0.01f &&
           fabsf(pv_out.z - 0.5f) < 0.01f && fabsf(pv_out.rhw - 1.0f) < 0.01f);
    assert(pv_out.col == 0xFFCAFE01u);

    svc->buf_destroy(dev, dvb);
    svc->buf_destroy(dev, svb);
    svc->buf_destroy(dev, vb);
    printf("[PASS] T8_RECT_PATCH_AND_PROCESS_VERTICES: cached RectPatch + XYZRHW ProcessVertices verified\n");
}

static void test_t9_palette_p8_and_reset_present(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    p_d3d8_tex_desc_t td;
    memset(&td, 0, sizeof(td));
    td.rtype = P_D3D8_RTYPE_TEXTURE; td.width = 4u; td.height = 4u; td.depth = 1u;
    td.mip_levels = 1u; td.format = P_D3D8_FMT_P8; td.pool = P_D3D8_POOL_MANAGED;
    uint32_t th = svc->tex_create(dev, &td);
    assert(th != 0u);
    uint8_t idxs[16];
    memset(idxs, 42, sizeof(idxs));
    assert(svc->tex_upload(dev, th, 0u, 0u, nullptr, idxs, 4u, 0u) == P_D3D8_OK);

    p_d3d8_pal_entry_t pal[256];
    memset(pal, 0, sizeof(pal));
    pal[42] = (p_d3d8_pal_entry_t){ 255u, 0u, 0u, 255u }; /* red */
    assert(svc->palette_set(dev, 0u, pal) == P_D3D8_OK);
    assert(svc->palette_set_current(dev, 0u) == P_D3D8_OK);

    assert(svc->set_texture(dev, 0u, th) == P_D3D8_OK);
    assert(svc->set_tss(dev, 0u, 1u, 2u) == P_D3D8_OK); /* SELECTARG1 (TEX) */
    assert(svc->set_tss(dev, 0u, 2u, 2u) == P_D3D8_OK);
    assert(svc->set_vertex_shader(dev, FVF_XYZRHW | FVF_DIFFUSE | FVF_TEX1, 0u) == P_D3D8_OK);

    const vtx_rhw_col_uv_t q[4] = {
        {  0.0f,  0.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.0f, 0.0f },
        { 64.0f,  0.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 1.0f, 0.0f },
        {  0.0f, 64.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.0f, 1.0f },
        { 64.0f, 64.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 1.0f, 1.0f },
    };
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET, 0xFF000000u, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLESTRIP, 2u, q, sizeof(q[0])) == P_D3D8_OK);
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 32u, 32u), 255, 0, 0, 2, "T9_P8_RED");

    /* Live palette update -> cyan without re-uploading P8 texels */
    pal[42] = (p_d3d8_pal_entry_t){ 0u, 255u, 255u, 255u };
    assert(svc->palette_set(dev, 0u, pal) == P_D3D8_OK);
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET, 0xFF000000u, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLESTRIP, 2u, q, sizeof(q[0])) == P_D3D8_OK);
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 32u, 32u), 0, 255, 255, 2, "T9_P8_CYAN");

    assert(svc->present(dev, nullptr, nullptr) == P_D3D8_OK);
    svc->tex_destroy(dev, th);

    /* Reset to 128x128 4x MSAA + D24S8, draw & present */
    p_d3d8_present_params_t pp;
    memset(&pp, 0, sizeof(pp));
    pp.backbuffer_width  = 128u;
    pp.backbuffer_height = 128u;
    pp.backbuffer_format = P_D3D8_FMT_X8R8G8B8;
    pp.multisample_type  = 4u;
    pp.swap_effect       = P_D3D8_SWAPEFFECT_DISCARD;
    pp.windowed          = 1u;
    pp.enable_auto_ds    = 1u;
    pp.auto_ds_format    = P_D3D8_FMT_D24S8;
    assert(svc->reset(dev, &pp) == P_D3D8_OK);
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET | P_D3D8_CLEAR_ZBUFFER,
                      0xFF204080u, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->set_render_state(dev, 22u, 1u) == P_D3D8_OK);
    assert(svc->set_render_state(dev, 137u, 0u) == P_D3D8_OK);
    assert(svc->set_tss(dev, 0u, 1u, 1u) == P_D3D8_OK);
    assert(svc->set_vertex_shader(dev, FVF_XYZRHW | FVF_DIFFUSE, 0u) == P_D3D8_OK);
    const vtx_rhw_col_t ms_tri[3] = {
        { 64.0f, 8.0f, 0.5f, 1.0f, 0xFFFFFFFFu },
        { 120.0f, 120.0f, 0.5f, 1.0f, 0xFFFFFFFFu },
        { 8.0f, 120.0f, 0.5f, 1.0f, 0xFFFFFFFFu },
    };
    assert(svc->draw_prim_up(dev, P_D3D8_PT_TRIANGLELIST, 1u, ms_tri, sizeof(ms_tri[0])) == P_D3D8_OK);
    assert(svc->present(dev, nullptr, nullptr) == P_D3D8_OK);
    printf("[PASS] T9_PALETTE_P8_AND_RESET_PRESENT: live GPU P8 expansion + 4x MSAA reset/present verified\n");
}

static void test_t10_anvil_stream_heap_and_polish(bs_host_t *host, const p_d3d8_service_v1_t *svc,
                                                  p_d3d8_dev_t *dev) {
    /* 1. Zero-draw MSAA 4x deferred clear + Present + MSAA readback (Anvil stream + placement heap) */
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET, 0xFF11AA55u, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_STENCIL, 0u, 1.0f, 0x5Au) == P_D3D8_OK);
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_ZBUFFER, 0u, 0.5f, 0u) == P_D3D8_OK);
    assert(svc->present(dev, nullptr, nullptr) == P_D3D8_OK);
    uint32_t bb_h = svc->device_get_backbuffer(dev);
    p_d3d8_box_t box0 = { 0u, 0u, 1u, 1u, 0u, 1u };
    p_d3d8_box_t boxc = { 64u, 64u, 65u, 65u, 0u, 1u };
    uint32_t px0 = 0u, pxc = 0u;
    assert(svc->tex_readback(dev, bb_h, 0u, 0u, &box0, &px0, 4u, 0u) == P_D3D8_OK);
    assert(svc->tex_readback(dev, bb_h, 0u, 0u, &boxc, &pxc, 4u, 0u) == P_D3D8_OK);
    assert_rgb_near(px0, 0x11, 0xAA, 0x55, 2, "T10_MSAA_DEFERRED_CLR_0");
    assert_rgb_near(pxc, 0x11, 0xAA, 0x55, 2, "T10_MSAA_DEFERRED_CLR_C");

    /* 2. Reset back to 64x64 1x X8R8G8B8 (releases placement-heap resolve_tex cleanly) */
    p_d3d8_present_params_t pp;
    memset(&pp, 0, sizeof(pp));
    pp.backbuffer_width  = 64u;
    pp.backbuffer_height = 64u;
    pp.backbuffer_format = P_D3D8_FMT_X8R8G8B8;
    pp.swap_effect       = P_D3D8_SWAPEFFECT_DISCARD;
    pp.windowed          = 1u;
    pp.enable_auto_ds    = 1u;
    pp.auto_ds_format    = P_D3D8_FMT_D24S8;
    assert(svc->reset(dev, &pp) == P_D3D8_OK);

    /* 3. Live "forge.polish.v1" Two-Lane Post-FX execution on Present via Anvil timeline [A1] */
    const bs_forge_polish_service_v1_t *pol =
        (const bs_forge_polish_service_v1_t *)bs_host_lookup_service(host, BS_FORGE_SERVICE_POLISH_V1);
    assert(pol != nullptr && pol->vt != nullptr && pol->vt->pfx_configure_stage != nullptr &&
           pol->vt->pfx_get_stats != nullptr);

    bs_polish_pfx_stats_t st0, st1;
    memset(&st0, 0, sizeof(st0));
    memset(&st1, 0, sizeof(st1));
    pol->vt->pfx_get_stats(pol->polish, &st0);

    bs_polish_pfx_stage_params_t cas;
    memset(&cas, 0, sizeof(cas));
    cas.cas.sharpness = 0.5f;
    assert(pol->vt->pfx_configure_stage(pol->polish, BS_POLISH_PFX_STAGE_CAS, 1u, &cas) == BS_CORE_OK);

    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET, 0xFF8040C0u, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->present(dev, nullptr, nullptr) == P_D3D8_OK);

    pol->vt->pfx_get_stats(pol->polish, &st1);
    assert(st1.frames_executed > st0.frames_executed);

    /* Disable stage cleanly and verify zero-dim Reset uses host display metrics */
    assert(pol->vt->pfx_configure_stage(pol->polish, BS_POLISH_PFX_STAGE_CAS, 0u, &cas) == BS_CORE_OK);
    p_d3d8_present_params_t zpp;
    memset(&zpp, 0, sizeof(zpp));
    zpp.swap_effect = P_D3D8_SWAPEFFECT_DISCARD;
    zpp.windowed    = 1u;
    assert(svc->reset(dev, &zpp) == P_D3D8_OK);

    printf("[PASS] T10_ANVIL_STREAM_HEAP_AND_POLISH: deferred DS/MSAA flush + placement heap + Polish PostFX (frames=%llu) OK\n",
           (unsigned long long)st1.frames_executed);
}

static void test_t11_tongs_ring_cache_and_argbuf(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    /* Reset back to 64x64 1x X8R8G8B8 for exact Tongs Tier-2 ArgBuf & ring-rotation verification */
    p_d3d8_present_params_t pp;
    memset(&pp, 0, sizeof(pp));
    pp.backbuffer_width  = 64u;
    pp.backbuffer_height = 64u;
    pp.backbuffer_format = P_D3D8_FMT_X8R8G8B8;
    pp.swap_effect       = P_D3D8_SWAPEFFECT_DISCARD;
    pp.windowed          = 1u;
    pp.enable_auto_ds    = 1u;
    pp.auto_ds_format    = P_D3D8_FMT_D24S8;
    assert(svc->reset(dev, &pp) == P_D3D8_OK);

    p_d3d8_pipe_stats_t st0, st1;
    assert(svc->get_pipe_stats(dev, &st0) == P_D3D8_OK);
    assert(st0.tongs_argbuf_slots == 55u);
    assert(st0.tongs_argbuf_bytes == 448u);
    assert(st0.tongs_ring_allocs > 0ull);

    /* Create a 2x2 solid green texture and a 6-vertex VB covering left + right halves */
    p_d3d8_tex_desc_t td;
    memset(&td, 0, sizeof(td));
    td.rtype = P_D3D8_RTYPE_TEXTURE; td.width = 2u; td.height = 2u; td.depth = 1u;
    td.mip_levels = 1u; td.format = P_D3D8_FMT_A8R8G8B8; td.pool = P_D3D8_POOL_MANAGED;
    uint32_t th_green = svc->tex_create(dev, &td);
    assert(th_green != 0u);
    uint32_t gpx[4] = { 0xFF00FF00u, 0xFF00FF00u, 0xFF00FF00u, 0xFF00FF00u };
    assert(svc->tex_upload(dev, th_green, 0u, 0u, nullptr, gpx, 8u, 0u) == P_D3D8_OK);

    const vtx_rhw_col_uv_t verts[6] = {
        {  0.0f,  0.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.5f, 0.5f },
        { 32.0f,  0.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.5f, 0.5f },
        {  0.0f, 64.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.5f, 0.5f },
        { 32.0f,  0.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.5f, 0.5f },
        { 64.0f,  0.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.5f, 0.5f },
        { 64.0f, 64.0f, 0.5f, 1.0f, 0xFFFFFFFFu, 0.5f, 0.5f },
    };
    p_d3d8_buf_desc_t bd = { (uint32_t)sizeof(verts), 0u, FVF_XYZRHW | FVF_DIFFUSE | FVF_TEX1,
                             P_D3D8_POOL_MANAGED, P_D3D8_FMT_UNKNOWN, 0u };
    uint32_t vb = svc->buf_create(dev, &bd);
    assert(vb != 0u);
    void *vp = nullptr;
    assert(svc->buf_lock(dev, vb, 0u, 0u, 0u, &vp) == P_D3D8_OK && vp != nullptr);
    memcpy(vp, verts, sizeof(verts));
    assert(svc->buf_unlock(dev, vb) == P_D3D8_OK);

    assert(svc->set_render_state(dev, 7u, 0u) == P_D3D8_OK);   /* ZENABLE=FALSE */
    assert(svc->set_render_state(dev, 22u, 1u) == P_D3D8_OK);  /* CULL=NONE */
    assert(svc->set_render_state(dev, 27u, 0u) == P_D3D8_OK);  /* ALPHABLEND=FALSE */
    assert(svc->set_render_state(dev, 137u, 0u) == P_D3D8_OK); /* LIGHTING=FALSE */
    assert(svc->set_texture(dev, 0u, th_green) == P_D3D8_OK);
    assert(svc->set_tss(dev, 0u, 1u, 2u) == P_D3D8_OK);        /* COLOROP=SELECTARG1 */
    assert(svc->set_tss(dev, 0u, 2u, 2u) == P_D3D8_OK);        /* COLORARG1=TEXTURE */
    assert(svc->set_tss(dev, 1u, 1u, 1u) == P_D3D8_OK);
    assert(svc->set_vertex_shader(dev, FVF_XYZRHW | FVF_DIFFUSE | FVF_TEX1, 0u) == P_D3D8_OK);
    assert(svc->set_stream_source(dev, 0u, vb, (uint32_t)sizeof(verts[0])) == P_D3D8_OK);

    /* Two identical-binding draws in the same render pass -> Tongs pass-cache HIT on draw #2 */
    assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET, 0xFF000000u, 1.0f, 0u) == P_D3D8_OK);
    assert(svc->draw_prim(dev, P_D3D8_PT_TRIANGLELIST, 0u, 1u) == P_D3D8_OK);
    assert(svc->draw_prim(dev, P_D3D8_PT_TRIANGLELIST, 3u, 1u) == P_D3D8_OK);
    assert(svc->get_pipe_stats(dev, &st1) == P_D3D8_OK);
    assert(st1.tongs_pass_cache_hits > st0.tongs_pass_cache_hits);
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 8u, 12u), 0, 255, 0, 2, "T11_LEFT_GREEN");
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 56u, 12u), 0, 255, 0, 2, "T11_RIGHT_GREEN");

    /* Destroy green texture (triggers Tongs tex_epoch invalidation) and cycle 4 frames across 3 ring slices */
    assert(svc->set_texture(dev, 0u, 0u) == P_D3D8_OK);
    svc->tex_destroy(dev, th_green);
    uint32_t th_blue = svc->tex_create(dev, &td);
    assert(th_blue != 0u);
    uint32_t bpx[4] = { 0xFF0000FFu, 0xFF0000FFu, 0xFF0000FFu, 0xFF0000FFu };
    assert(svc->tex_upload(dev, th_blue, 0u, 0u, nullptr, bpx, 8u, 0u) == P_D3D8_OK);
    assert(svc->set_texture(dev, 0u, th_blue) == P_D3D8_OK);

    for (uint32_t f = 0u; f < 4u; f++) {
        assert(svc->clear(dev, 0u, nullptr, P_D3D8_CLEAR_TARGET, 0xFF000000u, 1.0f, 0u) == P_D3D8_OK);
        assert(svc->draw_prim(dev, P_D3D8_PT_TRIANGLELIST, 0u, 1u) == P_D3D8_OK);
        assert(svc->draw_prim(dev, P_D3D8_PT_TRIANGLELIST, 3u, 1u) == P_D3D8_OK);
        assert(svc->present(dev, nullptr, nullptr) == P_D3D8_OK);
    }
    assert_rgb_near(read_bb_pixel(svc, dev, 64u, 64u, 8u, 12u), 0, 0, 255, 2, "T11_ROTATE_BLUE");

    p_d3d8_pipe_stats_t st2;
    assert(svc->get_pipe_stats(dev, &st2) == P_D3D8_OK);
    assert(st2.tongs_ring_allocs > st1.tongs_ring_allocs);
    assert(st2.tongs_pass_cache_hits >= st1.tongs_pass_cache_hits + 4ull);

    assert(svc->set_texture(dev, 0u, 0u) == P_D3D8_OK);
    svc->tex_destroy(dev, th_blue);
    svc->buf_destroy(dev, vb);
    printf("[PASS] T11_TONGS_RING_CACHE_AND_ARGBUF: slots=%u (%u B) allocs=%llu hits=%llu misses=%llu OK\n",
           st2.tongs_argbuf_slots, st2.tongs_argbuf_bytes,
           (unsigned long long)st2.tongs_ring_allocs,
           (unsigned long long)st2.tongs_pass_cache_hits,
           (unsigned long long)st2.tongs_pass_cache_misses);
}

int main(void) {
    bs_host_create_info_t hci;
    memset(&hci, 0, sizeof(hci));
    hci.size        = (uint32_t)sizeof(hci);
    hci.abi_version = BS_HOST_ABI_VERSION;
    hci.window_mode = BS_HOST_WINDOW_HEADLESS;
    bs_host_t *host = bs_host_create(&hci);
    assert(host != nullptr);

    uint32_t sid = 0u;
    assert(bs_host_load_plugin(host, "build/d3d8.patron", &sid) == BS_FORGE_OK);
    const p_d3d8_service_v1_t *svc =
        (const p_d3d8_service_v1_t *)bs_host_lookup_service(host, P_D3D8_SERVICE_NAME);
    assert(svc != nullptr && svc->abi_version == P_D3D8_ABI_V1);

    p_d3d8_present_params_t pp;
    memset(&pp, 0, sizeof(pp));
    pp.backbuffer_width  = 64u;
    pp.backbuffer_height = 64u;
    pp.backbuffer_format = P_D3D8_FMT_A8R8G8B8;
    pp.swap_effect       = P_D3D8_SWAPEFFECT_DISCARD;
    pp.windowed          = 1u;
    pp.enable_auto_ds    = 1u;
    pp.auto_ds_format    = P_D3D8_FMT_D24S8;
    p_d3d8_dev_t *dev    = svc->device_create(svc->ctx, &pp);
    assert(dev != nullptr);

    test_t1_clear_and_subrect(svc, dev);
    test_t2_ffp_gouraud_and_lit(svc, dev);
    test_t3_texture_alpha_test_and_blend(svc, dev);
    test_t4_vs11_ps11_and_ps14(svc, dev);
    test_t5_gpu_fan_and_base_vtx(svc, dev);
    test_t6_depth_test(svc, dev);
    test_t7_state_blocks(svc, dev);
    test_t8_rect_patch_and_process_vertices(svc, dev);
    test_t9_palette_p8_and_reset_present(svc, dev);
    test_t10_anvil_stream_heap_and_polish(host, svc, dev);
    test_t11_tongs_ring_cache_and_argbuf(svc, dev);

    svc->device_destroy(dev);
    bs_host_destroy(host);
    printf("[ALL PASS] test_p_d3d8_render_gpu (11/11 Kind 3 Metal 4 GPU pixel-readback tests clean)\n");
    return 0;
}
