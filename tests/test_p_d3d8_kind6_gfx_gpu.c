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
    p_d3d8_wire_handle_req_t dh = {dev.dev_h, 0u};
    p_d3d8_wire_status_rep_t st;
    if (dev.dev_h) (void)rpc_do(rpc, P_D3D8_OP_DEV_DESTROY, &dh, sizeof(dh), &st, sizeof(st));
    bs_host_destroy(host);
    if (rc != 0) fprintf(stderr, "[FAIL] test_p_d3d8_kind6_gfx_gpu rc=%d\n", rc);
    else printf("[PASS] test_p_d3d8_kind6_gfx_gpu (write_mask, psize_tri)\n");
    return rc;
}
