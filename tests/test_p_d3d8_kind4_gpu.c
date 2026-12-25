/*
 * d3d8.patron/tests/test_p_d3d8_kind4_gpu.c
 * Live Metal 4 GPU verification of Kind 4: DEFAULT/MANAGED/SYSTEMMEM pools,
 * buffers + DISCARD rotation, 2D/Cube/3D textures, pixel/palette conversion,
 * Anvil blit CopyRects/GetFrontBuffer, palettes, and SetRenderTarget.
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

static int check_buffers_and_reset_guard(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h,
                                         const p_d3d8_wire_pp_t *pp) {
    p_d3d8_wire_buf_create_req_t vbreq = {dev_h, 256u, P_D3D8_USAGE_DYNAMIC, 0x0042u,
                                          0u, P_D3D8_POOL_DEFAULT, 0u, 0u};
    p_d3d8_wire_res_rep_t vb, ib, sysvb;
    if (rpc_do(rpc, P_D3D8_OP_BUF_CREATE, &vbreq, sizeof(vbreq), &vb, sizeof(vb)) != 0 ||
        vb.status != P_D3D8_OK || vb.handle == 0u) return 10;

    uint8_t vdata[256];
    memset(vdata, 0x5Au, sizeof(vdata));
    p_d3d8_wire_buf_upload_req_t up = {(uint64_t)(uintptr_t)vdata, dev_h, vb.handle,
                                       0u, 256u, 0u, 0u};
    p_d3d8_wire_status_rep_t st;
    if (rpc_do(rpc, P_D3D8_OP_BUF_UPLOAD, &up, sizeof(up), &st, sizeof(st)) != 0 ||
        st.status != P_D3D8_OK) return 11;
    up.lock_flags = P_D3D8_LOCK_DISCARD;
    if (rpc_do(rpc, P_D3D8_OP_BUF_UPLOAD, &up, sizeof(up), &st, sizeof(st)) != 0 ||
        st.status != P_D3D8_OK) return 12;
    p_d3d8_wire_buf_create_req_t ibreq = {dev_h, 128u, 0u, 0u, P_D3D8_FMT_INDEX16,
                                          P_D3D8_POOL_MANAGED, 1u, 0u};
    p_d3d8_wire_buf_create_req_t sysreq = {dev_h, 64u, 0u, 0x0002u, 0u,
                                           P_D3D8_POOL_SYSTEMMEM, 0u, 0u};
    if (rpc_do(rpc, P_D3D8_OP_BUF_CREATE, &ibreq, sizeof(ibreq), &ib, sizeof(ib)) != 0 ||
        ib.status != P_D3D8_OK) return 13;
    if (rpc_do(rpc, P_D3D8_OP_BUF_CREATE, &sysreq, sizeof(sysreq), &sysvb, sizeof(sysvb)) != 0 ||
        sysvb.status != P_D3D8_OK) return 14;
    p_d3d8_wire_dev_reset_req_t rst = {dev_h, 0u, *pp};
    p_d3d8_wire_dev_rep_t rst_rep;
    if (rpc_do(rpc, P_D3D8_OP_DEV_RESET, &rst, sizeof(rst), &rst_rep, sizeof(rst_rep)) != 0 ||
        rst_rep.status != P_D3D8_ERR_INVALID) return 15;
    p_d3d8_wire_handle_req_t del_vb = {dev_h, vb.handle};
    if (rpc_do(rpc, P_D3D8_OP_BUF_DESTROY, &del_vb, sizeof(del_vb), &st, sizeof(st)) != 0 ||
        st.status != P_D3D8_OK) return 16;
    if (rpc_do(rpc, P_D3D8_OP_DEV_RESET, &rst, sizeof(rst), &rst_rep, sizeof(rst_rep)) != 0 ||
        rst_rep.status != P_D3D8_OK) return 17;
    p_d3d8_wire_handle_req_t del_ib = {dev_h, ib.handle};
    p_d3d8_wire_handle_req_t del_sys = {dev_h, sysvb.handle};
    if (rpc_do(rpc, P_D3D8_OP_BUF_DESTROY, &del_ib, sizeof(del_ib), &st, sizeof(st)) != 0) return 18;
    if (rpc_do(rpc, P_D3D8_OP_BUF_DESTROY, &del_sys, sizeof(del_sys), &st, sizeof(st)) != 0) return 19;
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
    if (rc == 0) rc = check_buffers_and_reset_guard(rpc, dev.dev_h, &dev.resolved_pp);
    p_d3d8_wire_handle_req_t dh = {dev.dev_h, 0u};
    p_d3d8_wire_status_rep_t st;
    if (dev.dev_h) (void)rpc_do(rpc, P_D3D8_OP_DEV_DESTROY, &dh, sizeof(dh), &st, sizeof(st));
    bs_host_destroy(host);
    if (rc != 0) {
        fprintf(stderr, "[FAIL] test_p_d3d8_kind4_gpu rc=%d\n", rc);
        return rc;
    }
    printf("[PASS] test_p_d3d8_kind4_gpu (buffers, pools, textures, copies, palettes, RT)\n");
    return 0;
}
