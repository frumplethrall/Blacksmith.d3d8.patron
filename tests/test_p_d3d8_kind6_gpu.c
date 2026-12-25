/*
 * d3d8.patron/tests/test_p_d3d8_kind6_gpu.c
 * Live Apple Silicon Metal 4 pixel-readback GPU test for Kind 6: Clear,
 * XYZRHW alpha-blended DrawPrimitiveUP, 3D lit+textured TRIANGLEFAN draw,
 * custom vs_1_1+ps_1_1 shader draw, state blocks, ProcessVertices, and patches.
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

static int check_clear_and_xyzrhw(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    p_d3d8_wire_handle_req_t dh = {dev_h, 0u};
    p_d3d8_wire_status_rep_t st;
    p_d3d8_wire_clear_req_t cl = {0ull, dev_h, 0u, 3u, 0xFF6495EDu, 1.0f, 0u};
    if (rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl, sizeof(cl), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) != 0) return 10;
    uint8_t px[4] = {0, 0, 0, 0};
    if (readback_center(rpc, dev_h, px) != 0) return 11;
    if (!near_u8(px[0], 0xED, 2) || !near_u8(px[1], 0x95, 2) ||
        !near_u8(px[2], 0x64, 2) || !near_u8(px[3], 0xFF, 2)) {
        fprintf(stderr, "clear mismatch BGRA=(%u,%u,%u,%u)\n", px[0], px[1], px[2], px[3]);
        return 12;
    }
    if (set_rs(rpc, dev_h, 22u, 1u) != 0 || set_rs(rpc, dev_h, 7u, 0u) != 0 ||
        set_rs(rpc, dev_h, 27u, 1u) != 0 || set_rs(rpc, dev_h, 19u, 5u) != 0 ||
        set_rs(rpc, dev_h, 20u, 6u) != 0) return 13;
    p_d3d8_wire_handle_req_t vsb = {dev_h, 0x0044u};
    if (rpc_do(rpc, P_D3D8_OP_VS_BIND, &vsb, sizeof(vsb), &st, sizeof(st)) != 0) return 14;
    struct { float x, y, z, rhw; uint32_t col; } vtx[3] = {
        {-10.0f, -10.0f, 0.5f, 1.0f, 0x80FF0000u},
        {140.0f, -10.0f, 0.5f, 1.0f, 0x80FF0000u},
        {-10.0f, 140.0f, 0.5f, 1.0f, 0x80FF0000u},
    };
    p_d3d8_wire_draw_up_req_t up = {
        (uint64_t)(uintptr_t)vtx, 0ull, dev_h, 4u, 1u, 20u, 0u, 3u, 0u, 60u, 0u, 0u,
    };
    if (rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_DRAW_PRIM_UP, &up, sizeof(up), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) != 0) return 15;
    if (readback_center(rpc, dev_h, px) != 0) return 16;
    if (!near_u8(px[0], 118, 4) || !near_u8(px[1], 74, 4) || !near_u8(px[2], 178, 4)) {
        fprintf(stderr, "xyzrhw blend mismatch BGRA=(%u,%u,%u,%u)\n", px[0], px[1], px[2], px[3]);
        return 17;
    }
    return 0;
}
