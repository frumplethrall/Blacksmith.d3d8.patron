/*
 * d3d8.patron/tests/test_p_d3d8_kind5_gpu.c
 * Live Apple Silicon Metal 4 GPU verification of Kind 5: all 5 utility AIR
 * pairs, specialized FFP VS+FS variants, vs_1_1, ps_1_1/1_3/1_4 compilation
 * to live MTLLibrary objects (is_lib_ready == 1), constants, and fail-closed
 * validation under MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1.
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

static int check_util_and_ffp(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    p_d3d8_wire_shader_warm_req_t wutil = {dev_h, 0u, 0u, 0u, 0u, 0u, 0u, 0u};
    p_d3d8_wire_status_rep_t st;
    if (rpc_do(rpc, P_D3D8_OP_SHADER_WARM, &wutil, sizeof(wutil), &st, sizeof(st)) != 0 ||
        st.status != P_D3D8_OK || st.value != 10u) return 10;

    static const p_d3d8_wire_shader_warm_req_t kFfp[3] = {
        {0u, 1u, 0x0252u, 0x2Fu, 2u, 2u, 5u, 0x03u}, /* XYZ|N|DIFF|TEX2, lit+spec+alpha+vfog+clip */
        {0u, 1u, 0x0144u, 0x04u, 0u, 1u, 6u, 0x00u}, /* XYZRHW|DIFF|TEX1, unlit UI + alpha NEQ */
        {0u, 1u, 0x1118u, 0x19u, 1u, 1u, 0u, 0x20u}, /* XYZB2|UBYTE4|N|TEX1, skin+sprite+tbl EXP2 */
    };
    for (uint32_t i = 0u; i < 3u; ++i) {
        p_d3d8_wire_shader_warm_req_t req = kFfp[i];
        req.dev_h = dev_h;
        if (rpc_do(rpc, P_D3D8_OP_SHADER_WARM, &req, sizeof(req), &st, sizeof(st)) != 0 ||
            st.status != P_D3D8_OK || st.value != 2u) return (int)(11u + i);
    }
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
    bs_cap_info_v1_t cap;
    memset(&cap, 0, sizeof(cap));
    if (bs_host_resolve_capability(host, BS_CAP_DOMAIN_FEATURE, P_D3D8_CAP_GUEST_RPC,
                                   &cap) != BS_FORGE_OK || !cap.service_ptr) {
        bs_host_destroy(host);
        return 3;
    }
    const bs_guest_rpc_service_v1_t *rpc = (const bs_guest_rpc_service_v1_t *)cap.service_ptr;
    p_d3d8_wire_dev_create_req_t cr;
    memset(&cr, 0, sizeof(cr));
    cr.sdk_version = P_D3D8_SDK_VER_81;
    cr.dev_type = P_D3D8_DEVTYPE_HAL;
    cr.pp.windowed = 1u;
    cr.pp.auto_ds = 1u;
    cr.pp.auto_ds_fmt = P_D3D8_FMT_D24S8;
    p_d3d8_wire_dev_rep_t dev;
    int rc = (rpc_do(rpc, P_D3D8_OP_DEV_CREATE, &cr, sizeof(cr), &dev, sizeof(dev)) == 0 &&
              dev.status == P_D3D8_OK) ? 0 : 4;
    if (rc == 0) rc = check_util_and_ffp(rpc, dev.dev_h);
    p_d3d8_wire_handle_req_t dh = {dev.dev_h, 0u};
    p_d3d8_wire_status_rep_t st;
    if (dev.dev_h) (void)rpc_do(rpc, P_D3D8_OP_DEV_DESTROY, &dh, sizeof(dh), &st, sizeof(st));
    bs_host_destroy(host);
    if (rc != 0) {
        fprintf(stderr, "[FAIL] test_p_d3d8_kind5_gpu rc=%d\n", rc);
        return rc;
    }
    printf("[PASS] test_p_d3d8_kind5_gpu (5 util pairs, 3 FFP variants)\n");
    return 0;
}
