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

typedef struct tex_case {
    uint32_t fmt, w, h, pitch, bytes;
} tex_case_t;
static int make_tex(const bs_guest_rpc_service_v1_t *rpc, const p_d3d8_wire_tex_create_req_t *cr,
                    uint32_t *out_h) {
    p_d3d8_wire_res_rep_t rep;
    if (rpc_do(rpc, P_D3D8_OP_TEX_CREATE, cr, (uint32_t)sizeof(*cr), &rep, sizeof(rep)) != 0 ||
        rep.status != P_D3D8_OK || rep.handle == 0u) return -1;
    *out_h = rep.handle;
    return 0;
}
static int check_palettes_and_2d(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h,
                                 uint32_t *out_bgra_h) {
    static const tex_case_t kCases[6] = {
        {P_D3D8_FMT_A8R8G8B8, 16u, 16u, 64u, 1024u}, {P_D3D8_FMT_DXT1, 8u, 8u, 16u, 32u},
        {P_D3D8_FMT_R5G6B5, 8u, 8u, 16u, 128u}, {P_D3D8_FMT_A4R4G4B4, 8u, 8u, 16u, 128u},
        {P_D3D8_FMT_L8, 8u, 8u, 8u, 64u}, {P_D3D8_FMT_P8, 8u, 8u, 8u, 64u},
    };
    p_d3d8_wire_palette_t pin, pout;
    memset(&pin, 0, sizeof(pin));
    pin.dev_h = dev_h;
    pin.palette_idx = 3u;
    for (uint32_t i = 0u; i < 256u; ++i) pin.entries[i] = 0xFF000000u | (i << 16) | i;
    p_d3d8_wire_status_rep_t st;
    p_d3d8_wire_handle_req_t pget = {dev_h, 3u}, pqry = {dev_h, 0xFFFFFFFFu};
    if (rpc_do(rpc, P_D3D8_OP_PALETTE_SET, &pin, sizeof(pin), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_PALETTE_GET, &pget, sizeof(pget), &pout, sizeof(pout)) != 0 ||
        pout.entries[42] != pin.entries[42]) return 20;
    if (rpc_do(rpc, P_D3D8_OP_PALETTE_BIND, &pget, sizeof(pget), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_PALETTE_BIND, &pqry, sizeof(pqry), &st, sizeof(st)) != 0 ||
        st.value != 3u) return 21;
    uint8_t pix[1024];
    memset(pix, 0x3Cu, sizeof(pix));
    for (uint32_t i = 0u; i < 6u; ++i) {
        const tex_case_t *tc = &kCases[i];
        p_d3d8_wire_tex_create_req_t cr = {dev_h, P_D3D8_TEX_KIND_2D, tc->w, tc->h, 1u, 0u, 0u,
                                           tc->fmt, P_D3D8_POOL_MANAGED, 0u, 1u, 0u};
        uint32_t h = 0u;
        if (make_tex(rpc, &cr, &h) != 0) return (int)(22u + i);
        p_d3d8_wire_tex_upload_req_t up = {(uint64_t)(uintptr_t)pix, dev_h, h, 0u, 0u, 0u, 0u,
                                           tc->w, tc->h, tc->pitch, tc->bytes, 0u, 0u};
        if (rpc_do(rpc, P_D3D8_OP_TEX_UPLOAD, &up, sizeof(up), &st, sizeof(st)) != 0 ||
            st.status != P_D3D8_OK) return (int)(22u + i);
        if (i == 0u) *out_bgra_h = h;
    }
    p_d3d8_wire_tex_upload_req_t mip1 = {(uint64_t)(uintptr_t)pix, dev_h, *out_bgra_h, 1u, 0u,
                                         0u, 0u, 8u, 8u, 32u, 256u, 0u, 0u};
    return (rpc_do(rpc, P_D3D8_OP_TEX_UPLOAD, &mip1, sizeof(mip1), &st, sizeof(st)) == 0 &&
            st.status == P_D3D8_OK) ? 0 : 30;
}

static int check_cube_vol_and_copies(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h,
                                     uint32_t h_bgra) {
    static const p_d3d8_wire_tex_create_req_t kSpecs[5] = {
        {0u, P_D3D8_TEX_KIND_CUBE, 16u, 16u, 1u, 2u, 0u, P_D3D8_FMT_A8R8G8B8,
         P_D3D8_POOL_MANAGED, 0u, 1u, 0u},
        {0u, P_D3D8_TEX_KIND_VOLUME, 8u, 8u, 4u, 1u, 0u, P_D3D8_FMT_A8R8G8B8,
         P_D3D8_POOL_MANAGED, 0u, 1u, 0u},
        {0u, P_D3D8_TEX_KIND_SURFACE, 16u, 16u, 1u, 1u, P_D3D8_USAGE_RENDERTARGET,
         P_D3D8_FMT_A8R8G8B8, P_D3D8_POOL_DEFAULT, 0u, 0u, 0u},
        {0u, P_D3D8_TEX_KIND_SURFACE, 16u, 16u, 1u, 1u, P_D3D8_USAGE_DEPTHSTENCIL,
         P_D3D8_FMT_D24S8, P_D3D8_POOL_DEFAULT, 0u, 0u, 0u},
        {0u, P_D3D8_TEX_KIND_SURFACE, 16u, 16u, 1u, 1u, 0u, P_D3D8_FMT_A8R8G8B8,
         P_D3D8_POOL_SYSTEMMEM, 0u, 1u, 0u},
    };
    uint32_t h[5] = {0u};
    for (uint32_t i = 0u; i < 5u; ++i) {
        p_d3d8_wire_tex_create_req_t r = kSpecs[i];
        r.dev_h = dev_h;
        if (make_tex(rpc, &r, &h[i]) != 0) return (int)(31u + i);
    }
    uint8_t img[1024];
    memset(img, 0x77u, sizeof(img));
    p_d3d8_wire_status_rep_t st;
    p_d3d8_wire_tex_upload_req_t ups[3] = {
        {(uint64_t)(uintptr_t)img, dev_h, h[0], 0u, 5u, 0u, 0u, 16u, 16u, 64u, 1024u, 0u, 0u},
        {(uint64_t)(uintptr_t)img, dev_h, h[1], 0u, 3u, 0u, 0u, 8u, 8u, 32u, 256u, 0u, 0u},
        {(uint64_t)(uintptr_t)img, dev_h, h[4], 0u, 0u, 0u, 0u, 16u, 16u, 64u, 1024u, 0u, 0u},
    };
    p_d3d8_wire_tex_copy_req_t cps[3] = {
        {dev_h, h[4], h[2], 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 16u, 16u},
        {dev_h, h[2], h_bgra, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 16u, 16u},
        {dev_h, 0u, h[4], 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 16u, 16u},
    };
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (rpc_do(rpc, P_D3D8_OP_TEX_UPLOAD, &ups[i], sizeof(ups[i]), &st, sizeof(st)) != 0 ||
            st.status != P_D3D8_OK) return 36;
    }
    for (uint32_t i = 0u; i < 3u; ++i) {
        if (rpc_do(rpc, P_D3D8_OP_TEX_COPY_RECTS, &cps[i], sizeof(cps[i]), &st, sizeof(st)) != 0 ||
            st.status != P_D3D8_OK) return 37;
    }
    p_d3d8_wire_rt_set_req_t rts = {dev_h, h[2], h[3], 3u}, rtr = {dev_h, 0u, 0u, 3u};
    return (rpc_do(rpc, P_D3D8_OP_RT_SET, &rts, sizeof(rts), &st, sizeof(st)) == 0 &&
            rpc_do(rpc, P_D3D8_OP_RT_SET, &rtr, sizeof(rtr), &st, sizeof(st)) == 0) ? 0 : 38;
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
    uint32_t h_bgra = 0u;
    if (rc == 0) rc = check_buffers_and_reset_guard(rpc, dev.dev_h, &dev.resolved_pp);
    if (rc == 0) rc = check_palettes_and_2d(rpc, dev.dev_h, &h_bgra);
    if (rc == 0) rc = check_cube_vol_and_copies(rpc, dev.dev_h, h_bgra);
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
