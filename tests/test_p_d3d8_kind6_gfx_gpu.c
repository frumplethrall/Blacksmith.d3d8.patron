/*
 * d3d8.patron/tests/test_p_d3d8_kind6_gfx_gpu.c
 * Live Metal 4 pixel-readback regressions for v0.3.0.3 visual fixes.
 */
#include "bs_abi_guest_rpc.h"
#include "bs_forge_services_contract.h"
#include "bs_shopkeep_host.h"
#include "p_d3d8_wire.h"
#include <stdio.h>
#include <string.h>

static int rpc_do(const bs_guest_rpc_service_v1_t *rpc, uint32_t op,
                  const void *in_b, uint32_t in_n, void *out_b, uint32_t out_n) {
    uint32_t got = 0u;
    int rc = rpc->call(rpc->ctx, op, in_b, in_n, out_b, out_n, &got);
    return (rc == BS_FORGE_OK && got >= out_n) ? 0 : -1;
}

static int set_rs(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h, uint32_t s, uint32_t v) {
    p_d3d8_wire_rs_req_t q = {dev_h, s, v, 0u};
    p_d3d8_wire_status_rep_t r;
    return (rpc_do(rpc, P_D3D8_OP_RS_SET, &q, sizeof(q), &r, sizeof(r)) == 0 &&
            r.status == P_D3D8_OK) ? 0 : -1;
}

static int set_tss(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h, uint32_t s, uint32_t t, uint32_t v) {
    p_d3d8_wire_tss_req_t q = {dev_h, s, t, v};
    p_d3d8_wire_status_rep_t r;
    return (rpc_do(rpc, P_D3D8_OP_TSS_SET, &q, sizeof(q), &r, sizeof(r)) == 0 && r.status == P_D3D8_OK) ? 0 : -1;
}

static int readback_center(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h, uint8_t px[4]) {
    uint8_t fb[64u * 64u * 4u];
    memset(fb, 0, sizeof(fb));
    p_d3d8_wire_readback_req_t rq = {
        (uint64_t)(uintptr_t)fb, dev_h, 64u, 64u, 64u * 4u, (uint32_t)sizeof(fb), 0u,
    };
    p_d3d8_wire_status_rep_t st;
    if (rpc_do(rpc, P_D3D8_OP_READBACK_RT, &rq, sizeof(rq), &st, sizeof(st)) != 0 ||
        st.status != P_D3D8_OK) return -1;
    memcpy(px, &fb[(32u * 64u + 32u) * 4u], 4u);
    return 0;
}

static int near_u8(uint8_t got, int want, int tol) {
    int d = (int)got - want;
    return (d >= -tol && d <= tol) ? 1 : 0;
}

struct PsizeVtx {
    float    x, y, z, rhw, psize;
    uint32_t col;
};

struct RhwUvVtx {
    float x, y, z, rhw, u, v;
};

static int make_tex_2x2(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h, uint32_t fmt,
                        const uint32_t px4[4], uint32_t *out_h) {
    p_d3d8_wire_tex_create_req_t tq = {.dev_h = dev_h, .kind = P_D3D8_TEX_KIND_2D, .width = 2u,
        .height = 2u, .depth = 1u, .levels = 1u, .format = fmt, .pool = P_D3D8_POOL_MANAGED};
    p_d3d8_wire_res_rep_t tr;
    p_d3d8_wire_status_rep_t st;
    if (rpc_do(rpc, P_D3D8_OP_TEX_CREATE, &tq, sizeof(tq), &tr, sizeof(tr)) ||
        tr.status != P_D3D8_OK) return -1;
    p_d3d8_wire_tex_upload_req_t tu = {
        (uint64_t)(uintptr_t)px4, dev_h, tr.handle, 0u, 0u, 0u, 0u, 2u, 2u, 8u, 16u, 0u, 0u,
    };
    if (rpc_do(rpc, P_D3D8_OP_TEX_UPLOAD, &tu, sizeof(tu), &st, sizeof(st)) ||
        st.status != P_D3D8_OK) return -1;
    *out_h = tr.handle;
    return 0;
}

static int check_write_mask_and_psize(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    p_d3d8_wire_handle_req_t dh = {dev_h, 0u}, vsb = {dev_h, 0x0064u};
    p_d3d8_wire_clear_req_t cl = {0ull, dev_h, 0u, 3u, 0x80204060u, 1.0f, 0u};
    p_d3d8_wire_status_rep_t st;
    struct PsizeVtx vtx[3] = {
        {-10.0f, -10.0f, 0.5f, 1.0f, 4.0f, 0xFFE0B0C0u},
        {140.0f, -10.0f, 0.5f, 1.0f, 4.0f, 0xFFE0B0C0u},
        {-10.0f, 140.0f, 0.5f, 1.0f, 4.0f, 0xFFE0B0C0u},
    };
    p_d3d8_wire_draw_up_req_t up = {
        (uint64_t)(uintptr_t)vtx, 0ull, dev_h, 4u, 1u, 24u, 0u, 3u, 0u, 72u, 0u, 0u,
    };
    uint8_t px[4] = {0u, 0u, 0u, 0u};
    if (set_rs(rpc, dev_h, 22u, 1u) || set_rs(rpc, dev_h, 7u, 0u) || set_rs(rpc, dev_h, 27u, 0u) ||
        set_rs(rpc, dev_h, 156u, 1u) || set_rs(rpc, dev_h, 157u, 1u) || set_rs(rpc, dev_h, 168u, 1u) ||
        rpc_do(rpc, P_D3D8_OP_VS_BIND, &vsb, sizeof(vsb), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl, sizeof(cl), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_DRAW_PRIM_UP, &up, sizeof(up), &st, sizeof(st)) || st.status != P_D3D8_OK ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) ||
        readback_center(rpc, dev_h, px)) return 10;
    if (!near_u8(px[0], 0x60, 2) || !near_u8(px[1], 0x40, 2) ||
        !near_u8(px[2], 0xE0, 2) || !near_u8(px[3], 0x80, 2)) return 11;
    return (set_rs(rpc, dev_h, 168u, 0xFu) || set_rs(rpc, dev_h, 156u, 0u) ||
            set_rs(rpc, dev_h, 157u, 0u)) ? 12 : 0;
}

static int check_ffp_ps11_alpha_and_x8(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    static const uint32_t kPs[] = {
        0xFFFF0101u, 0x00000042u, 0xB00F0000u, 0x00000001u, 0x800F0000u, 0xB0E40000u, 0x0000FFFFu,
    };
    uint32_t x8p[4] = {0x00108040u, 0x00108040u, 0x00108040u, 0x00108040u};
    uint32_t a8p[4] = {0x20FF0000u, 0x20FF0000u, 0x20FF0000u, 0x20FF0000u};
    uint32_t tx_x8 = 0u, tx_a8 = 0u;
    p_d3d8_wire_res_rep_t psr;
    p_d3d8_wire_ps_create_req_t pq = {(uint64_t)(uintptr_t)kPs, dev_h, 7u, 0u, 0u};
    if (make_tex_2x2(rpc, dev_h, P_D3D8_FMT_X8R8G8B8, x8p, &tx_x8) ||
        make_tex_2x2(rpc, dev_h, P_D3D8_FMT_A8R8G8B8, a8p, &tx_a8) ||
        rpc_do(rpc, P_D3D8_OP_PS_CREATE, &pq, sizeof(pq), &psr, sizeof(psr)) ||
        psr.status != P_D3D8_OK) return 20;
    struct RhwUvVtx vtx[3] = {
        {-10.0f, -10.0f, 0.5f, 1.0f, 0.5f, 0.5f}, {140.0f, -10.0f, 0.5f, 1.0f, 0.5f, 0.5f},
        {-10.0f, 140.0f, 0.5f, 1.0f, 0.5f, 0.5f},
    };
    p_d3d8_wire_draw_up_req_t up = {
        (uint64_t)(uintptr_t)vtx, 0ull, dev_h, 4u, 1u, 24u, 0u, 3u, 0u, 72u, 0u, 0u,
    };
    p_d3d8_wire_handle_req_t dh = {dev_h, 0u}, vsb = {dev_h, 0x0104u}, psb = {dev_h, psr.handle};
    p_d3d8_wire_handle_req_t ps0 = {dev_h, 0u}, h_x8 = {dev_h, tx_x8}, h_a8 = {dev_h, tx_a8};
    p_d3d8_wire_tss_req_t tb1 = {dev_h, 0u, 1u, tx_x8}, tb2 = {dev_h, 0u, 1u, tx_a8};
    p_d3d8_wire_tss_req_t tb0 = {dev_h, 0u, 1u, 0u};
    p_d3d8_wire_clear_req_t cl = {0ull, dev_h, 0u, 1u, 0xFF0000FFu, 1.0f, 0u};
    p_d3d8_wire_status_rep_t st;
    uint8_t px[4] = {0u, 0u, 0u, 0u};
    int rc = 0;
    if (rpc_do(rpc, P_D3D8_OP_VS_BIND, &vsb, sizeof(vsb), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_PS_BIND, &psb, sizeof(psb), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_TEX_BIND, &tb1, sizeof(tb1), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl, sizeof(cl), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_DRAW_PRIM_UP, &up, sizeof(up), &st, sizeof(st)) || st.status != P_D3D8_OK ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) ||
        readback_center(rpc, dev_h, px) || !near_u8(px[0], 0x40, 2) || !near_u8(px[1], 0x80, 2) ||
        !near_u8(px[2], 0x10, 2) || !near_u8(px[3], 0xFF, 2)) rc = 21;
    if (!rc && (rpc_do(rpc, P_D3D8_OP_TEX_BIND, &tb2, sizeof(tb2), &st, sizeof(st)) ||
        set_rs(rpc, dev_h, 15u, 1u) || set_rs(rpc, dev_h, 24u, 128u) || set_rs(rpc, dev_h, 25u, 5u) ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl, sizeof(cl), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_DRAW_PRIM_UP, &up, sizeof(up), &st, sizeof(st)) || st.status != P_D3D8_OK ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) ||
        readback_center(rpc, dev_h, px) || !near_u8(px[0], 0xFF, 2) || !near_u8(px[2], 0x00, 2))) rc = 22;
    if (!rc && (set_rs(rpc, dev_h, 24u, 16u) ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_DRAW_PRIM_UP, &up, sizeof(up), &st, sizeof(st)) || st.status != P_D3D8_OK ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) ||
        readback_center(rpc, dev_h, px) || !near_u8(px[0], 0x00, 2) || !near_u8(px[2], 0xFF, 2))) rc = 23;
    (void)set_rs(rpc, dev_h, 15u, 0u);
    (void)rpc_do(rpc, P_D3D8_OP_PS_BIND, &ps0, sizeof(ps0), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_TEX_BIND, &tb0, sizeof(tb0), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_PS_DESTROY, &psb, sizeof(psb), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_TEX_DESTROY, &h_x8, sizeof(h_x8), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_TEX_DESTROY, &h_a8, sizeof(h_a8), &st, sizeof(st));
    return rc;
}

struct RhwColVtx {
    float    x, y, z, rhw;
    uint32_t col;
};

static int check_uv_xform_and_mat(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    uint32_t split[4] = {0xFFFF0000u, 0xFF00FF00u, 0xFFFF0000u, 0xFF00FF00u};
    uint32_t tx = 0u;
    if (make_tex_2x2(rpc, dev_h, P_D3D8_FMT_A8R8G8B8, split, &tx)) return 30;
    p_d3d8_wire_xform_req_t xm = {.dev_h = dev_h, .xform_type = 16u,
        .m = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.5f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f}};
    struct RhwUvVtx qv[3] = {
        {-10.f, -10.f, 0.5f, 1.f, 0.25f, 0.5f}, {140.f, -10.f, 0.5f, 1.f, 0.25f, 0.5f},
        {-10.f, 140.f, 0.5f, 1.f, 0.25f, 0.5f},
    };
    p_d3d8_wire_draw_up_req_t up1 = {(uint64_t)(uintptr_t)qv, 0ull, dev_h, 4u, 1u, 24u, 0u, 3u, 0u, 72u, 0u, 0u};
    p_d3d8_wire_handle_req_t dh = {dev_h, 0u}, v_uv = {dev_h, 0x0104u}, v_pn = {dev_h, 0x0012u};
    p_d3d8_wire_handle_req_t htx = {dev_h, tx};
    p_d3d8_wire_tss_req_t tb1 = {dev_h, 0u, 1u, tx}, tb0 = {dev_h, 0u, 1u, 0u};
    p_d3d8_wire_clear_req_t cl = {0ull, dev_h, 0u, 1u, 0xFF000000u, 1.0f, 0u};
    p_d3d8_wire_status_rep_t st;
    uint8_t px[4] = {0u, 0u, 0u, 0u};
    int rc = 0;
    if (rpc_do(rpc, P_D3D8_OP_TEX_BIND, &tb1, sizeof(tb1), &st, sizeof(st)) ||
        set_tss(rpc, dev_h, 0u, 1u, 2u) || set_tss(rpc, dev_h, 0u, 2u, 2u) ||
        set_tss(rpc, dev_h, 0u, 16u, 1u) || set_tss(rpc, dev_h, 0u, 17u, 1u) ||
        set_tss(rpc, dev_h, 0u, 24u, 2u) ||
        rpc_do(rpc, P_D3D8_OP_XFORM_SET, &xm, sizeof(xm), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_VS_BIND, &v_uv, sizeof(v_uv), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl, sizeof(cl), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_DRAW_PRIM_UP, &up1, sizeof(up1), &st, sizeof(st)) || st.status != P_D3D8_OK ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) ||
        readback_center(rpc, dev_h, px) || !near_u8(px[0], 0, 2) ||
        !near_u8(px[1], 255, 2) || !near_u8(px[2], 0, 2)) rc = 31;
    (void)set_tss(rpc, dev_h, 0u, 24u, 0u);
    (void)rpc_do(rpc, P_D3D8_OP_TEX_BIND, &tb0, sizeof(tb0), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_TEX_DESTROY, &htx, sizeof(htx), &st, sizeof(st));
    if (rc) return rc;
    p_d3d8_wire_material_t mat = {.dev_h = dev_h, .diffuse = {0.f, 0.5f, 1.f, 1.f}, .power = 8.f};
    p_d3d8_wire_light_t lt = {.dev_h = dev_h, .type = 3u, .diffuse = {1.f, 1.f, 1.f, 1.f}, .dir = {0.f, 0.f, 1.f}};
    p_d3d8_wire_rs_req_t len = {dev_h, 0u, 1u, 0u};
    float pv[18] = {-2.f, -2.f, 0.5f, 0.f, 0.f, -1.f, 4.f, -2.f, 0.5f, 0.f, 0.f, -1.f,
                    -2.f, 4.f, 0.5f, 0.f, 0.f, -1.f};
    p_d3d8_wire_draw_up_req_t up2 = {(uint64_t)(uintptr_t)pv, 0ull, dev_h, 4u, 1u, 24u, 0u, 3u, 0u, 72u, 0u, 0u};
    if (rpc_do(rpc, P_D3D8_OP_MATERIAL_SET, &mat, sizeof(mat), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_LIGHT_SET, &lt, sizeof(lt), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_LIGHT_ENABLE, &len, sizeof(len), &st, sizeof(st)) ||
        set_tss(rpc, dev_h, 0u, 1u, 2u) || set_tss(rpc, dev_h, 0u, 2u, 0u) ||
        set_rs(rpc, dev_h, 137u, 1u) || set_rs(rpc, dev_h, 139u, 0u) ||
        set_rs(rpc, dev_h, 141u, 1u) || set_rs(rpc, dev_h, 145u, 1u) ||
        rpc_do(rpc, P_D3D8_OP_VS_BIND, &v_pn, sizeof(v_pn), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl, sizeof(cl), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_DRAW_PRIM_UP, &up2, sizeof(up2), &st, sizeof(st)) || st.status != P_D3D8_OK ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) ||
        readback_center(rpc, dev_h, px) || !near_u8(px[0], 255, 3) ||
        !near_u8(px[1], 128, 3) || !near_u8(px[2], 0, 3)) rc = 32;
    (void)set_rs(rpc, dev_h, 137u, 0u);
    return rc;
}

static int check_independent_ds_clear(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    struct RhwColVtx g[3] = {{-10.f, -10.f, 0.2f, 1.f, 0xFF00FF00u},
        {140.f, -10.f, 0.2f, 1.f, 0xFF00FF00u}, {-10.f, 140.f, 0.2f, 1.f, 0xFF00FF00u}};
    struct RhwColVtx r[3] = {{-10.f, -10.f, 0.5f, 1.f, 0xFFFF0000u},
        {140.f, -10.f, 0.5f, 1.f, 0xFFFF0000u}, {-10.f, 140.f, 0.5f, 1.f, 0xFFFF0000u}};
    p_d3d8_wire_draw_up_req_t upg = {(uint64_t)(uintptr_t)g, 0ull, dev_h, 4u, 1u, 20u, 0u, 3u, 0u, 60u, 0u, 0u};
    p_d3d8_wire_draw_up_req_t upr = {(uint64_t)(uintptr_t)r, 0ull, dev_h, 4u, 1u, 20u, 0u, 3u, 0u, 60u, 0u, 0u};
    p_d3d8_wire_handle_req_t dh = {dev_h, 0u}, vsb = {dev_h, 0x0044u};
    p_d3d8_wire_clear_req_t cl_all = {0ull, dev_h, 0u, 7u, 0xFF000000u, 1.0f, 0u};
    p_d3d8_wire_clear_req_t cl_stn = {0ull, dev_h, 0u, 4u, 0u, 1.0f, 0x5Au};
    p_d3d8_wire_status_rep_t st;
    uint8_t px[4] = {0u, 0u, 0u, 0u};
    if (set_rs(rpc, dev_h, 7u, 1u) || set_rs(rpc, dev_h, 14u, 1u) || set_rs(rpc, dev_h, 23u, 2u) ||
        rpc_do(rpc, P_D3D8_OP_VS_BIND, &vsb, sizeof(vsb), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl_all, sizeof(cl_all), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_DRAW_PRIM_UP, &upg, sizeof(upg), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl_stn, sizeof(cl_stn), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_DRAW_PRIM_UP, &upr, sizeof(upr), &st, sizeof(st)) || st.status != P_D3D8_OK ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) ||
        readback_center(rpc, dev_h, px) || !near_u8(px[0], 0, 2) ||
        !near_u8(px[1], 255, 2) || !near_u8(px[2], 0, 2)) return 40;
    return 0;
}

int main(int argc, char **argv) {
    const char *bundle = (argc > 1) ? argv[1] : "build/d3d8.patron";
    bs_host_create_info_t info = {.size = (uint32_t)sizeof(info),
        .abi_version = BS_HOST_ABI_VERSION, .window_mode = BS_HOST_WINDOW_HEADLESS};
    bs_host_t *host = bs_host_create(&info);
    uint32_t sid = 0u;
    bs_cap_info_v1_t cap = {0};
    if (!host || bs_host_load_plugin(host, bundle, &sid) != BS_FORGE_OK ||
        bs_host_resolve_capability(host, BS_CAP_DOMAIN_FEATURE, P_D3D8_CAP_GUEST_RPC, &cap) != BS_FORGE_OK ||
        !cap.service_ptr) {
        if (host) bs_host_destroy(host);
        return 1;
    }
    const bs_guest_rpc_service_v1_t *rpc = (const bs_guest_rpc_service_v1_t *)cap.service_ptr;
    p_d3d8_wire_dev_create_req_t cr = {.sdk_version = P_D3D8_SDK_VER_81, .dev_type = P_D3D8_DEVTYPE_HAL,
        .pp = {.bb_width = 64u, .bb_height = 64u, .bb_format = P_D3D8_FMT_A8R8G8B8,
               .windowed = 1u, .auto_ds = 1u, .auto_ds_fmt = P_D3D8_FMT_D24S8}};
    p_d3d8_wire_dev_rep_t dev;
    int rc = (rpc_do(rpc, P_D3D8_OP_DEV_CREATE, &cr, sizeof(cr), &dev, sizeof(dev)) == 0 &&
              dev.status == P_D3D8_OK) ? 0 : 2;
    if (rc == 0) rc = check_write_mask_and_psize(rpc, dev.dev_h);
    if (rc == 0) rc = check_ffp_ps11_alpha_and_x8(rpc, dev.dev_h);
    if (rc == 0) rc = check_uv_xform_and_mat(rpc, dev.dev_h);
    if (rc == 0) rc = check_independent_ds_clear(rpc, dev.dev_h);
    p_d3d8_wire_handle_req_t dh = {dev.dev_h, 0u};
    p_d3d8_wire_status_rep_t st;
    if (dev.dev_h) (void)rpc_do(rpc, P_D3D8_OP_DEV_DESTROY, &dh, sizeof(dh), &st, sizeof(st));
    bs_host_destroy(host);
    if (rc != 0) fprintf(stderr, "[FAIL] test_p_d3d8_kind6_gfx_gpu rc=%d\n", rc);
    else printf("[PASS] test_p_d3d8_kind6_gfx_gpu (write_mask, psize, ps11_alpha, x8, uv_xform, mat, ds_clr)\n");
    return rc;
}
