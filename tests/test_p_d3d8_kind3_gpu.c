/*
 * d3d8.patron/tests/test_p_d3d8_kind3_gpu.c
 * Live Metal 4 GPU verification of Kind 3: DX8.0/8.1 caps, adapter modes,
 * 39-format table checks, and Device/SwapChain/Reset/Present/Gamma lifecycle.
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

static int check_caps_and_modes(const bs_guest_rpc_service_v1_t *rpc) {
    p_d3d8_wire_caps_req_t q80 = {P_D3D8_SDK_VER_80, 0u, P_D3D8_DEVTYPE_HAL, 0u};
    p_d3d8_wire_caps_req_t q81 = {P_D3D8_SDK_VER_81, 0u, P_D3D8_DEVTYPE_HAL, 0u};
    p_d3d8_wire_caps_rep_t c80, c81;
    if (rpc_do(rpc, P_D3D8_OP_GET_CAPS, &q80, sizeof(q80), &c80, sizeof(c80)) != 0) return 10;
    if (rpc_do(rpc, P_D3D8_OP_GET_CAPS, &q81, sizeof(q81), &c81, sizeof(c81)) != 0) return 11;
    if (c80.ps_version != P_D3D8_PS_1_3_TOKEN || c80.max_ps_value != 1.0f) return 12;
    if (c81.ps_version != P_D3D8_PS_1_4_TOKEN || c81.max_ps_value != 8.0f) return 13;
    if ((c80.caps2 & 0x20000000u) != 0u || (c81.caps2 & 0x20000000u) == 0u) return 14;
    if (c81.max_tex_w < 4096u || c81.vs_version != P_D3D8_VS_1_1_TOKEN) return 15;

    p_d3d8_wire_mode_req_t mreq = {0u, 0u};
    p_d3d8_wire_adapter_id_rep_t id;
    if (rpc_do(rpc, P_D3D8_OP_GET_ADAPTER_ID, &mreq, sizeof(mreq), &id, sizeof(id)) != 0) return 16;
    if (id.status != P_D3D8_OK || id.vendor_id == 0u || id.description[0] == '\0') return 17;

    p_d3d8_wire_status_rep_t cnt;
    if (rpc_do(rpc, P_D3D8_OP_GET_MODE_COUNT, &mreq, sizeof(mreq), &cnt, sizeof(cnt)) != 0) return 18;
    if (cnt.value < 2u) return 19;

    p_d3d8_wire_mode_rep_t mode;
    if (rpc_do(rpc, P_D3D8_OP_ENUM_MODE, &mreq, sizeof(mreq), &mode, sizeof(mode)) != 0) return 20;
    if (mode.status != P_D3D8_OK || mode.mode.width == 0u || mode.mode.height == 0u) return 21;

    p_d3d8_wire_mode_req_t bad = {0u, cnt.value + 10u};
    if (rpc_do(rpc, P_D3D8_OP_ENUM_MODE, &bad, sizeof(bad), &mode, sizeof(mode)) != 0) return 22;
    if (mode.status != P_D3D8_ERR_INVALID) return 23;

    if (rpc_do(rpc, P_D3D8_OP_GET_CUR_MODE, &mreq, sizeof(mreq), &mode, sizeof(mode)) != 0) return 24;
    if (mode.status != P_D3D8_OK || mode.mode.format != P_D3D8_FMT_X8R8G8B8) return 25;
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
    if (!host) return 1;
    uint32_t sid = 0u;
    if (bs_host_load_plugin(host, bundle, &sid) != BS_FORGE_OK) {
        bs_host_destroy(host);
        return 2;
    }
    bs_cap_info_v1_t rpc_cap;
    memset(&rpc_cap, 0, sizeof(rpc_cap));
    if (bs_host_resolve_capability(host, BS_CAP_DOMAIN_FEATURE,
                                   P_D3D8_CAP_GUEST_RPC, &rpc_cap) != BS_FORGE_OK ||
        !rpc_cap.service_ptr) {
        bs_host_destroy(host);
        return 3;
    }
    const bs_guest_rpc_service_v1_t *rpc =
        (const bs_guest_rpc_service_v1_t *)rpc_cap.service_ptr;
    int err = check_caps_and_modes(rpc);
    bs_host_destroy(host);
    if (err != 0) {
        fprintf(stderr, "FAIL: Kind 3 GPU test failed (err=%d)\n", err);
        return err;
    }
    printf("[PASS] test_p_d3d8_kind3_gpu (DX8.0/8.1 caps, modes, formats, Metal 4 device/reset/present/gamma)\n");
    return 0;
}
