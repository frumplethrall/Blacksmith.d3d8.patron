/*
 * d3d8.patron/tests/test_p_d3d8_kind2_host.c
 * Real-boundary host test: loads build/d3d8.patron via blacksmith.bsmith under
 * MTL_DEBUG_LAYER=1 and verifies capabilities, DX8.0/8.1 ping, batch ring, and fail-closed checks.
 */
#include "bs_abi_guest_rpc.h"
#include "bs_shopkeep_host.h"
#include "p_d3d8_contract.h"
#include "p_d3d8_wire.h"

#include <stdio.h>
#include <string.h>

static int check_ping(const bs_guest_rpc_service_v1_t *rpc, uint32_t sdk_ver,
                      uint32_t nonce, uint32_t want_ps, uint32_t want_noops) {
    p_d3d8_wire_ping_req_t req = {sdk_ver, nonce};
    p_d3d8_wire_ping_rep_t rep;
    memset(&rep, 0, sizeof(rep));
    uint32_t out_len = 0u;
    int rc = rpc->call(rpc->ctx, P_D3D8_OP_PING, &req, (uint32_t)sizeof(req),
                       &rep, (uint32_t)sizeof(rep), &out_len);
    if (rc != BS_FORGE_OK || out_len != (uint32_t)sizeof(rep)) return 1;
    if (rep.status != P_D3D8_OK || rep.wire_version != P_D3D8_WIRE_VERSION) return 2;
    if (rep.echo_nonce != nonce || rep.max_vs_token != P_D3D8_VS_1_1_TOKEN) return 3;
    if (rep.max_ps_token != want_ps || rep.batch_noop_count != want_noops) return 4;
    if (rep.temper_gpu_bytes == 0ull) return 5;
    return 0;
}

static int check_batch_and_bounds(const bs_guest_rpc_service_v1_t *rpc) {
    uint8_t stream[5u * (sizeof(bs_guest_rpc_batch_hdr_t) + sizeof(p_d3d8_wire_noop_req_t))];
    uint32_t off = 0u;
    for (uint32_t i = 1u; i <= 5u; ++i) {
        bs_guest_rpc_batch_hdr_t hdr = {P_D3D8_OP_BATCH_NOOP, (uint32_t)sizeof(p_d3d8_wire_noop_req_t)};
        p_d3d8_wire_noop_req_t body = {i, 0u};
        memcpy(stream + off, &hdr, sizeof(hdr));
        off += (uint32_t)sizeof(hdr);
        memcpy(stream + off, &body, sizeof(body));
        off += (uint32_t)sizeof(body);
    }
    if (rpc->exec_batch(rpc->ctx, stream, off) != BS_FORGE_OK) return 10;
    if (check_ping(rpc, P_D3D8_SDK_VER_81, 0xCAFEBABEu, P_D3D8_PS_1_4_TOKEN, 15u) != 0) return 11;

    p_d3d8_wire_ping_req_t bad_req = {999u, 1u};
    p_d3d8_wire_ping_rep_t rep;
    uint32_t out_len = 0u;
    if (rpc->call(rpc->ctx, P_D3D8_OP_PING, &bad_req, (uint32_t)sizeof(bad_req),
                  &rep, (uint32_t)sizeof(rep), &out_len) == BS_FORGE_OK) return 12;
    if (rpc->call(rpc->ctx, 999u, &bad_req, (uint32_t)sizeof(bad_req),
                  &rep, (uint32_t)sizeof(rep), &out_len) == BS_FORGE_OK) return 13;
    if (rpc->call(rpc->ctx, P_D3D8_OP_PING, &bad_req, 2u,
                  &rep, (uint32_t)sizeof(rep), &out_len) == BS_FORGE_OK) return 14;
    if (rpc->exec_batch(rpc->ctx, stream, 4u) == BS_FORGE_OK) return 15;
    return 0;
}

int main(int argc, char **argv) {
    const char *bundle = (argc > 1) ? argv[1] : "build/d3d8.patron";
    bs_host_create_info_t info;
    memset(&info, 0, sizeof(info));
    info.size = (uint32_t)sizeof(info);
    info.abi_version = BS_HOST_ABI_VERSION;
    info.window_mode = BS_HOST_WINDOW_HEADLESS;

    bs_host_t *host = bs_host_create(&info);
    if (!host) {
        fprintf(stderr, "FAIL: bs_host_create returned NULL\n");
        return 1;
    }
    uint32_t sid = 0u;
    int rc = bs_host_load_plugin(host, bundle, &sid);
    if (rc != BS_FORGE_OK || sid == 0u) {
        fprintf(stderr, "FAIL: bs_host_load_plugin(%s) rc=%d\n", bundle, rc);
        bs_host_destroy(host);
        return 2;
    }

    const p_d3d8_service_v1_t *svc =
        (const p_d3d8_service_v1_t *)bs_host_lookup_service(host, P_D3D8_SERVICE_NAME);
    bs_cap_info_v1_t drv_cap, rpc_cap;
    memset(&drv_cap, 0, sizeof(drv_cap));
    memset(&rpc_cap, 0, sizeof(rpc_cap));
    int ok_drv = bs_host_resolve_capability(host, BS_CAP_DOMAIN_DRIVER, P_D3D8_CAP_DRIVER, &drv_cap);
    int ok_rpc = bs_host_resolve_capability(host, BS_CAP_DOMAIN_FEATURE, P_D3D8_CAP_GUEST_RPC, &rpc_cap);
    if (!svc || !svc->ping || ok_drv != BS_FORGE_OK || ok_rpc != BS_FORGE_OK || !rpc_cap.service_ptr) {
        fprintf(stderr, "FAIL: service or capability lookup failed\n");
        bs_host_destroy(host);
        return 3;
    }

    const bs_guest_rpc_service_v1_t *rpc = (const bs_guest_rpc_service_v1_t *)rpc_cap.service_ptr;
    int err = check_ping(rpc, P_D3D8_SDK_VER_80, 0x12345678u, P_D3D8_PS_1_3_TOKEN, 0u);
    if (err == 0) err = check_batch_and_bounds(rpc);
    bs_host_destroy(host);
    if (err != 0) {
        fprintf(stderr, "FAIL: Kind 2 host verification failed (err=%d)\n", err);
        return err;
    }
    printf("[PASS] test_p_d3d8_kind2_host (DX8.0/8.1 ping, 5-pkt batch ring, fail-closed bounds)\n");
    return 0;
}
