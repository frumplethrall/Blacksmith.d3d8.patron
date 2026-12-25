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

static int check_vs11_and_consts(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    static const uint32_t kDecl[] = {
        0x20000000u, 0x40020000u, 0x40020003u, 0x40040005u, 0x40060007u,
        0x82000008u, 0x3F800000u, 0x40000000u, 0x40400000u, 0x40800000u, 0xFFFFFFFFu,
    };
    static const uint32_t kVs11[] = {
        P_D3D8_VS_1_1_TOKEN,
        20u, 0xC00F0000u, 0x90E40000u, 0xA0E40000u, /* m4x4 oPos, v0, c0 */
        8u,  0x80010000u, 0x90E40003u, 0xA0E40004u, /* dp3 r0.x, v3, c4 */
        16u, 0x800F0001u, 0x80E40000u,              /* lit r1, r0 */
        7u,  0x80080002u, 0x80000001u,              /* rsq r2.w, r1.x */
        1u,  0xB0010000u, 0x80550001u,              /* mov a0.x, r1.y */
        2u,  0xD00F0000u, 0x90E40005u, 0xA0E42008u, /* add oD0, v5, c[a0.x + 8] */
        1u,  0xE00F0000u, 0x90E40007u,              /* mov oT0, v7 */
        0x0000FFFFu,
    };
    p_d3d8_wire_vs_create_req_t vreq = {
        (uint64_t)(uintptr_t)kDecl, (uint64_t)(uintptr_t)kVs11, dev_h,
        (uint32_t)(sizeof(kDecl) / 4u), (uint32_t)(sizeof(kVs11) / 4u), 0u,
    };
    p_d3d8_wire_res_rep_t vrep;
    if (rpc_do(rpc, P_D3D8_OP_VS_CREATE, &vreq, sizeof(vreq), &vrep, sizeof(vrep)) != 0 ||
        vrep.status != P_D3D8_OK || (vrep.handle & 1u) != 1u) return 20;
    p_d3d8_wire_const_get_req_t cg = {dev_h, 8u, 1u, 0u};
    p_d3d8_wire_shader_const_t cb;
    if (rpc_do(rpc, P_D3D8_OP_VS_GET_CONST, &cg, sizeof(cg), &cb, sizeof(cb)) != 0 ||
        cb.data[0] != 1.0f || cb.data[3] != 4.0f) return 21;
    p_d3d8_wire_shader_const_t cb2 = {
        .dev_h = dev_h, .start_reg = 4u, .vec4_count = 1u, .data = {[0] = 7.5f, [3] = -2.0f},
    };
    p_d3d8_wire_status_rep_t st;
    if (rpc_do(rpc, P_D3D8_OP_VS_SET_CONST, &cb2, sizeof(cb2), &st, sizeof(st)) != 0) return 22;
    cg.start_reg = 4u;
    if (rpc_do(rpc, P_D3D8_OP_VS_GET_CONST, &cg, sizeof(cg), &cb, sizeof(cb)) != 0 ||
        cb.data[0] != 7.5f || cb.data[3] != -2.0f) return 23;
    p_d3d8_wire_handle_req_t bnd = {dev_h, vrep.handle}, qry = {dev_h, 0xFFFFFFFFu};
    p_d3d8_wire_handle_req_t bad = {dev_h, 0x10999999u};
    if (rpc_do(rpc, P_D3D8_OP_VS_BIND, &bnd, sizeof(bnd), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_VS_BIND, &qry, sizeof(qry), &st, sizeof(st)) != 0 ||
        st.value != vrep.handle) return 24;
    if (rpc_do(rpc, P_D3D8_OP_VS_BIND, &bad, sizeof(bad), &st, sizeof(st)) != 0 ||
        st.status != P_D3D8_ERR_INVALID) return 25;
    if (rpc_do(rpc, P_D3D8_OP_VS_DESTROY, &bnd, sizeof(bnd), &st, sizeof(st)) != 0 ||
        st.status != P_D3D8_OK) return 26;
    return 0;
}

static int check_ps1x_and_errors(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    static const uint32_t kPs11[] = {
        0xFFFF0101u, 81u, 0xA00F0000u, 0x3F000000u, 0x3E800000u, 0x3F400000u, 0x3F800000u,
        66u, 0xB00F0000u, 65u, 0xB00F0000u,
        8u, 0x801F0000u, 0xB4E40000u, 0xA0E40000u,
        18u, 0x81070000u, 0x90E40000u, 0x80E40000u, 0xB0E40000u,
        0x40000001u, 0x80080000u, 0x90FF0000u,
        80u, 0x800F0000u, 0x80FF0000u, 0x80E40000u, 0x90E40001u, 0x0000FFFFu,
    };
    static const uint32_t kPs13[] = {
        P_D3D8_PS_1_3_TOKEN, 66u, 0xB00F0000u, 67u, 0xB00F0001u, 0xB0E40000u,
        5u, 0x800F0000u, 0xB0E40001u, 0x90E40000u, 0x0000FFFFu,
    };
    static const uint32_t kPs14[] = {
        P_D3D8_PS_1_4_TOKEN, 64u, 0x80070001u, 0xB0E40000u, 66u, 0x800F0000u, 0xB0E40000u,
        89u, 0x80030001u, 0x80E40001u, 0x80E40000u, 0x0000FFFDu,
        66u, 0x800F0002u, 0x89E40001u, 88u, 0x800F0000u, 0x80E40002u, 0x80E40000u, 0x90E40000u,
        0x0000FFFFu,
    };
    static const uint32_t kBad[] = {0xFFFF0200u, 0x0000FFFFu};
    const uint32_t *progs[3] = {kPs11, kPs13, kPs14};
    uint32_t lens[3] = {sizeof(kPs11) / 4u, sizeof(kPs13) / 4u, sizeof(kPs14) / 4u};
    p_d3d8_wire_res_rep_t prep;
    p_d3d8_wire_status_rep_t st;
    for (uint32_t i = 0u; i < 3u; ++i) {
        p_d3d8_wire_ps_create_req_t req = {(uint64_t)(uintptr_t)progs[i], dev_h, lens[i], 0u, 0u};
        if (rpc_do(rpc, P_D3D8_OP_PS_CREATE, &req, sizeof(req), &prep, sizeof(prep)) != 0 ||
            prep.status != P_D3D8_OK || prep.handle == 0u) return (int)(30u + i);
        p_d3d8_wire_handle_req_t h = {dev_h, prep.handle};
        if (rpc_do(rpc, P_D3D8_OP_PS_BIND, &h, sizeof(h), &st, sizeof(st)) != 0 ||
            rpc_do(rpc, P_D3D8_OP_PS_DESTROY, &h, sizeof(h), &st, sizeof(st)) != 0) return 35;
    }
    p_d3d8_wire_ps_create_req_t bad = {(uint64_t)(uintptr_t)kBad, dev_h, 2u, 0u, 0u};
    if (rpc_do(rpc, P_D3D8_OP_PS_CREATE, &bad, sizeof(bad), &prep, sizeof(prep)) == 0) return 36;
    p_d3d8_wire_shader_const_t pc = {
        .dev_h = dev_h, .start_reg = 2u, .vec4_count = 1u, .data = {[1] = 0.75f},
    };
    p_d3d8_wire_const_get_req_t pg = {dev_h, 2u, 1u, 0u};
    if (rpc_do(rpc, P_D3D8_OP_PS_SET_CONST, &pc, sizeof(pc), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_PS_GET_CONST, &pg, sizeof(pg), &pc, sizeof(pc)) != 0 ||
        pc.data[1] != 0.75f) return 37;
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
    if (rc == 0) rc = check_vs11_and_consts(rpc, dev.dev_h);
    if (rc == 0) rc = check_ps1x_and_errors(rpc, dev.dev_h);
    p_d3d8_wire_handle_req_t dh = {dev.dev_h, 0u};
    p_d3d8_wire_status_rep_t st;
    if (dev.dev_h) (void)rpc_do(rpc, P_D3D8_OP_DEV_DESTROY, &dh, sizeof(dh), &st, sizeof(st));
    bs_host_destroy(host);
    if (rc != 0) {
        fprintf(stderr, "[FAIL] test_p_d3d8_kind5_gpu rc=%d\n", rc);
        return rc;
    }
    printf("[PASS] test_p_d3d8_kind5_gpu (5 util pairs, 3 FFP, vs_1_1, ps_1_1/1_3/1_4, consts)\n");
    return 0;
}
