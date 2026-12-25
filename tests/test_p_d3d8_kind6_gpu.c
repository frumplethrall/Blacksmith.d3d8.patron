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
    struct XyzRhwVtx {
        float    x, y, z, rhw;
        uint32_t col;
    };
    struct XyzRhwVtx vtx[3] = {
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

static int check_custom_shader_draw(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    static const uint32_t kDecl[] = {0x20000000u, 0x40030000u, 0xFFFFFFFFu};
    static const uint32_t kVs[] = {P_D3D8_VS_1_1_TOKEN, 1u, 0xC00F0000u, 0x90E40000u, 0x0000FFFFu};
    static const uint32_t kPs[] = {0xFFFF0101u, 1u, 0x800F0000u, 0xA0E40000u, 0x0000FFFFu};
    p_d3d8_wire_vs_create_req_t vq = {
        (uint64_t)(uintptr_t)kDecl, (uint64_t)(uintptr_t)kVs, dev_h, 3u, 5u, 0u,
    };
    p_d3d8_wire_ps_create_req_t pq = {(uint64_t)(uintptr_t)kPs, dev_h, 5u, 0u, 0u};
    p_d3d8_wire_res_rep_t vr, pr;
    p_d3d8_wire_status_rep_t st;
    if (rpc_do(rpc, P_D3D8_OP_VS_CREATE, &vq, sizeof(vq), &vr, sizeof(vr)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_PS_CREATE, &pq, sizeof(pq), &pr, sizeof(pr)) != 0) return 20;
    p_d3d8_wire_handle_req_t vh = {dev_h, vr.handle}, ph = {dev_h, pr.handle};
    p_d3d8_wire_handle_req_t dh = {dev_h, 0u};
    p_d3d8_wire_shader_const_t pc = {
        .dev_h = dev_h, .start_reg = 0u, .vec4_count = 1u,
        .data = {0.25f, 0.75f, 0.50f, 1.0f},
    };
    p_d3d8_wire_clear_req_t cl = {0ull, dev_h, 0u, 1u, 0xFF000000u, 1.0f, 0u};
    float tri[12] = {-1.0f, -1.0f, 0.5f, 1.0f, 3.0f, -1.0f, 0.5f, 1.0f, -1.0f, 3.0f, 0.5f, 1.0f};
    p_d3d8_wire_draw_up_req_t up = {
        (uint64_t)(uintptr_t)tri, 0ull, dev_h, 4u, 1u, 16u, 0u, 3u, 0u, 48u, 0u, 0u,
    };
    if (set_rs(rpc, dev_h, 27u, 0u) != 0 ||
        rpc_do(rpc, P_D3D8_OP_VS_BIND, &vh, sizeof(vh), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_PS_BIND, &ph, sizeof(ph), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_PS_SET_CONST, &pc, sizeof(pc), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl, sizeof(cl), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_DRAW_PRIM_UP, &up, sizeof(up), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) != 0) return 21;
    uint8_t px[4] = {0, 0, 0, 0};
    int bad = readback_center(rpc, dev_h, px);
    (void)rpc_do(rpc, P_D3D8_OP_PS_BIND, &dh, sizeof(dh), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_VS_DESTROY, &vh, sizeof(vh), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_PS_DESTROY, &ph, sizeof(ph), &st, sizeof(st));
    if (bad != 0) return 22;
    if (!near_u8(px[0], 128, 3) || !near_u8(px[1], 191, 3) ||
        !near_u8(px[2], 64, 3) || !near_u8(px[3], 255, 3)) {
        fprintf(stderr, "vs11/ps11 mismatch BGRA=(%u,%u,%u,%u)\n", px[0], px[1], px[2], px[3]);
        return 23;
    }
    return 0;
}

static int check_state_blocks(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    p_d3d8_wire_status_rep_t st;
    p_d3d8_wire_rs_req_t sb0 = {dev_h, 0u, 0u, 0u}, sb1 = {dev_h, 1u, 0u, 0u};
    p_d3d8_wire_tss_req_t tset = {dev_h, 0u, 1u, 2u}, tget = {dev_h, 0u, 1u, 0u};
    p_d3d8_wire_rs_req_t rget = {dev_h, 22u, 0u, 0u};
    if (set_rs(rpc, dev_h, 22u, 3u) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SB_CMD, &sb0, sizeof(sb0), &st, sizeof(st)) != 0 ||
        set_rs(rpc, dev_h, 22u, 1u) != 0 ||
        rpc_do(rpc, P_D3D8_OP_TSS_SET, &tset, sizeof(tset), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SB_CMD, &sb1, sizeof(sb1), &st, sizeof(st)) != 0) return 30;
    uint32_t tok1 = st.value;
    p_d3d8_wire_rs_req_t ap1 = {dev_h, 3u, tok1, 0u}, dl1 = {dev_h, 5u, tok1, 0u};
    if (set_rs(rpc, dev_h, 22u, 2u) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SB_CMD, &ap1, sizeof(ap1), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_RS_GET, &rget, sizeof(rget), &st, sizeof(st)) != 0 ||
        st.value != 1u ||
        rpc_do(rpc, P_D3D8_OP_TSS_GET, &tget, sizeof(tget), &st, sizeof(st)) != 0 ||
        st.value != 2u) return 31;
    p_d3d8_wire_rs_req_t cr = {dev_h, 2u, 1u, 0u};
    if (rpc_do(rpc, P_D3D8_OP_SB_CMD, &cr, sizeof(cr), &st, sizeof(st)) != 0) return 32;
    uint32_t tok2 = st.value;
    p_d3d8_wire_rs_req_t cap = {dev_h, 4u, tok2, 0u}, ap2 = {dev_h, 3u, tok2, 0u};
    p_d3d8_wire_rs_req_t dl2 = {dev_h, 5u, tok2, 0u};
    if (set_rs(rpc, dev_h, 22u, 3u) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SB_CMD, &cap, sizeof(cap), &st, sizeof(st)) != 0 ||
        set_rs(rpc, dev_h, 22u, 1u) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SB_CMD, &ap2, sizeof(ap2), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_RS_GET, &rget, sizeof(rget), &st, sizeof(st)) != 0 ||
        st.value != 3u) return 33;
    (void)rpc_do(rpc, P_D3D8_OP_SB_CMD, &dl1, sizeof(dl1), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_SB_CMD, &dl2, sizeof(dl2), &st, sizeof(st));
    return set_rs(rpc, dev_h, 22u, 1u) == 0 ? 0 : 34;
}

static int check_3d_lit_tex_fan(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    p_d3d8_wire_res_rep_t tr, vr, ir;
    p_d3d8_wire_status_rep_t st;
    p_d3d8_wire_tex_create_req_t tq = {
        dev_h, P_D3D8_TEX_KIND_2D, 2u, 2u, 1u, 1u, 0u, P_D3D8_FMT_A8R8G8B8,
        P_D3D8_POOL_MANAGED, 0u, 0u, 0u,
    };
    uint32_t gpx[4] = {0xFF00FF00u, 0xFF00FF00u, 0xFF00FF00u, 0xFF00FF00u};
    if (rpc_do(rpc, P_D3D8_OP_TEX_CREATE, &tq, sizeof(tq), &tr, sizeof(tr)) != 0) return 40;
    p_d3d8_wire_tex_upload_req_t tu = {
        (uint64_t)(uintptr_t)gpx, dev_h, tr.handle, 0u, 0u, 0u, 0u, 2u, 2u, 8u, 16u, 0u, 0u,
    };
    p_d3d8_wire_buf_create_req_t vq = {dev_h, 128u, 0u, 0x112u, 0u, P_D3D8_POOL_MANAGED, 0u, 0u};
    p_d3d8_wire_buf_create_req_t iq = {dev_h, 8u, 0u, 0u, 101u, P_D3D8_POOL_MANAGED, 1u, 0u};
    if (rpc_do(rpc, P_D3D8_OP_TEX_UPLOAD, &tu, sizeof(tu), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_BUF_CREATE, &vq, sizeof(vq), &vr, sizeof(vr)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_BUF_CREATE, &iq, sizeof(iq), &ir, sizeof(ir)) != 0) return 41;
    float vd[32] = {
        -1, -1, 0.5f, 0, 0, -1, 0, 0,  1, -1, 0.5f, 0, 0, -1, 1, 0,
         1,  1, 0.5f, 0, 0, -1, 1, 1, -1,  1, 0.5f, 0, 0, -1, 0, 1,
    };
    uint16_t id[4] = {0, 1, 2, 3};
    p_d3d8_wire_buf_upload_req_t vu = {(uint64_t)(uintptr_t)vd, dev_h, vr.handle, 0u, 128u, 0u, 0u};
    p_d3d8_wire_buf_upload_req_t iu = {(uint64_t)(uintptr_t)id, dev_h, ir.handle, 0u, 8u, 0u, 0u};
    p_d3d8_wire_material_t mat;
    memset(&mat, 0, sizeof(mat));
    mat.dev_h = dev_h;
    mat.diffuse[0] = mat.diffuse[1] = mat.diffuse[2] = mat.diffuse[3] = 1.0f;
    p_d3d8_wire_light_t lt;
    memset(&lt, 0, sizeof(lt));
    lt.dev_h = dev_h;
    lt.type = 3u;
    lt.diffuse[0] = lt.diffuse[1] = lt.diffuse[2] = lt.diffuse[3] = 1.0f;
    lt.dir[2] = 1.0f;
    p_d3d8_wire_rs_req_t len = {dev_h, 0u, 1u, 0u};
    p_d3d8_wire_tss_req_t tb = {dev_h, 0u, 1u, tr.handle}, t0 = {dev_h, 0u, 1u, 4u};
    p_d3d8_wire_stream_req_t vs = {dev_h, 0u, vr.handle, 32u}, is = {dev_h, 0u, ir.handle, 0u};
    p_d3d8_wire_stream_req_t sr;
    p_d3d8_wire_handle_req_t fvf = {dev_h, 0x112u}, dh = {dev_h, 0u};
    p_d3d8_wire_clear_req_t cl = {0ull, dev_h, 0u, 1u, 0xFF000000u, 1.0f, 0u};
    p_d3d8_wire_draw_req_t dr = {dev_h, 6u, 0u, 2u, 4u, 0u, 0u, 0u};
    if (rpc_do(rpc, P_D3D8_OP_BUF_UPLOAD, &vu, sizeof(vu), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_BUF_UPLOAD, &iu, sizeof(iu), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_MATERIAL_SET, &mat, sizeof(mat), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_LIGHT_SET, &lt, sizeof(lt), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_LIGHT_ENABLE, &len, sizeof(len), &st, sizeof(st)) != 0 ||
        set_rs(rpc, dev_h, 137u, 1u) != 0 || set_rs(rpc, dev_h, 139u, 0u) != 0 ||
        rpc_do(rpc, P_D3D8_OP_TEX_BIND, &tb, sizeof(tb), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_TSS_SET, &t0, sizeof(t0), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_STREAM_SET, &vs, sizeof(vs), &sr, sizeof(sr)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_INDICES_SET, &is, sizeof(is), &sr, sizeof(sr)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_VS_BIND, &fvf, sizeof(fvf), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl, sizeof(cl), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_DRAW_INDEXED, &dr, sizeof(dr), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) != 0) return 42;
    uint8_t px[4] = {0, 0, 0, 0};
    int bad = readback_center(rpc, dev_h, px);
    p_d3d8_wire_tss_req_t tu0 = {dev_h, 0u, 1u, 0u};
    p_d3d8_wire_handle_req_t h1 = {dev_h, tr.handle}, h2 = {dev_h, vr.handle}, h3 = {dev_h, ir.handle};
    (void)rpc_do(rpc, P_D3D8_OP_TEX_BIND, &tu0, sizeof(tu0), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_TEX_DESTROY, &h1, sizeof(h1), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_BUF_DESTROY, &h2, sizeof(h2), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_BUF_DESTROY, &h3, sizeof(h3), &st, sizeof(st));
    if (bad != 0) return 43;
    if (!near_u8(px[0], 0, 3) || !near_u8(px[1], 255, 3) || !near_u8(px[2], 0, 3)) {
        fprintf(stderr, "3d lit/tex fan mismatch BGRA=(%u,%u,%u,%u)\n", px[0], px[1], px[2], px[3]);
        return 44;
    }
    return 0;
}

static int check_proc_and_patch(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    p_d3d8_wire_res_rep_t sr, dr;
    p_d3d8_wire_status_rep_t st;
    p_d3d8_wire_buf_create_req_t sq = {dev_h, 48u, 0u, 0x0002u, 0u, P_D3D8_POOL_MANAGED, 0u, 0u};
    p_d3d8_wire_buf_create_req_t dq = {dev_h, 64u, 0u, 0x0004u, 0u, P_D3D8_POOL_MANAGED, 0u, 0u};
    if (rpc_do(rpc, P_D3D8_OP_BUF_CREATE, &sq, sizeof(sq), &sr, sizeof(sr)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_BUF_CREATE, &dq, sizeof(dq), &dr, sizeof(dr)) != 0) return 50;
    float pts[12] = {-0.5f, -0.5f, 0.5f, 0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
    p_d3d8_wire_buf_upload_req_t su = {(uint64_t)(uintptr_t)pts, dev_h, sr.handle, 0u, 48u, 0u, 0u};
    p_d3d8_wire_stream_req_t sb = {dev_h, 0u, sr.handle, 12u}, sb_rep;
    p_d3d8_wire_handle_req_t fvf = {dev_h, 0x0002u}, dh = {dev_h, 0u};
    p_d3d8_wire_proc_vtx_req_t pv = {dev_h, 0u, 0u, 4u, dr.handle, 0u, 0u, 0u};
    float segs[4] = {2.0f, 2.0f, 2.0f, 2.0f};
    p_d3d8_wire_patch_req_t pr = {
        (uint64_t)(uintptr_t)segs, dev_h, 7u, 0u, 0u, 2u, 2u, 2u, 0u, 1u, 1u, 0u, 0u,
    };
    p_d3d8_wire_patch_req_t pd = {0ull, dev_h, 7u, 2u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u};
    p_d3d8_wire_present_req_t pres;
    memset(&pres, 0, sizeof(pres));
    pres.dev_h = dev_h;
    int rc = 0;
    if (rpc_do(rpc, P_D3D8_OP_BUF_UPLOAD, &su, sizeof(su), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_STREAM_SET, &sb, sizeof(sb), &sb_rep, sizeof(sb_rep)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_VS_BIND, &fvf, sizeof(fvf), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_PROCESS_VERTICES, &pv, sizeof(pv), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_PATCH_DRAW, &pr, sizeof(pr), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_PATCH_DRAW, &pd, sizeof(pd), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_DEV_PRESENT, &pres, sizeof(pres), &st, sizeof(st)) != 0) rc = 51;
    p_d3d8_wire_handle_req_t h1 = {dev_h, sr.handle}, h2 = {dev_h, dr.handle};
    (void)rpc_do(rpc, P_D3D8_OP_BUF_DESTROY, &h1, sizeof(h1), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_BUF_DESTROY, &h2, sizeof(h2), &st, sizeof(st));
    return rc;
}

__attribute__((noinline)) static void clobber_stack_frame(void) {
    volatile uint8_t poison[4096];
    for (size_t i = 0u; i < sizeof(poison); ++i) poison[i] = 0xAAu;
}

static int check_unbound_draw_and_sc_lifecycle(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h,
                                               const p_d3d8_wire_pp_t *pp) {
    p_d3d8_wire_stream_req_t sb = {dev_h, 0u, 0u, 0u}, sb_rep;
    p_d3d8_wire_draw_req_t dr = {dev_h, 4u, 0u, 1u, 0u, 0u, 0u, 0u};
    p_d3d8_wire_status_rep_t st;
    if (rpc_do(rpc, P_D3D8_OP_STREAM_SET, &sb, sizeof(sb), &sb_rep, sizeof(sb_rep)) != 0) return 60;
    if (rpc_do(rpc, P_D3D8_OP_DRAW_PRIM, &dr, sizeof(dr), &st, sizeof(st)) != 0 ||
        st.status == P_D3D8_OK) return 61;
    p_d3d8_wire_dev_reset_req_t sr;
    memset(&sr, 0, sizeof(sr));
    sr.dev_h = dev_h;
    sr.pp = *pp;
    p_d3d8_wire_dev_rep_t srep;
    if (rpc_do(rpc, P_D3D8_OP_SWAPCHAIN_CREATE, &sr, sizeof(sr), &srep, sizeof(srep)) != 0 ||
        srep.status != P_D3D8_OK) return 62;
    p_d3d8_wire_present_req_t pres;
    memset(&pres, 0, sizeof(pres));
    pres.dev_h = dev_h;
    pres.sc_h = srep.sc_h;
    if (rpc_do(rpc, P_D3D8_OP_SWAPCHAIN_PRESENT, &pres, sizeof(pres), &st, sizeof(st)) != 0 ||
        st.status != P_D3D8_OK) return 63;
    p_d3d8_wire_handle_req_t sd = {dev_h, srep.sc_h};
    if (rpc_do(rpc, P_D3D8_OP_SWAPCHAIN_DESTROY, &sd, sizeof(sd), &st, sizeof(st)) != 0 ||
        st.status != P_D3D8_OK) return 64;
    uint8_t px[4] = {0u, 0u, 0u, 0u};
    if (readback_center(rpc, dev_h, px) != 0) return 65;
    return 0;
}

static int check_pinned_rt_and_bb_readback(const bs_guest_rpc_service_v1_t *rpc,
                                           uint32_t dev_h, uint32_t bb_h,
                                           const p_d3d8_wire_pp_t *pp) {
    p_d3d8_wire_handle_req_t dh = {dev_h, 0u};
    p_d3d8_wire_status_rep_t st;
    p_d3d8_wire_clear_req_t cl_bb = {0ull, dev_h, 0u, 1u, 0xFFFF1020u, 1.0f, 0u};
    if (rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl_bb, sizeof(cl_bb), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) != 0) return 70;
    p_d3d8_wire_tex_create_req_t tc = {
        dev_h, P_D3D8_TEX_KIND_SURFACE, 16u, 16u, 1u, 1u, 1u,
        P_D3D8_FMT_A8R8G8B8, P_D3D8_POOL_DEFAULT, 0u, 0u, 0u,
    };
    p_d3d8_wire_res_rep_t rt;
    if (rpc_do(rpc, P_D3D8_OP_TEX_CREATE, &tc, sizeof(tc), &rt, sizeof(rt)) != 0 ||
        rt.status != P_D3D8_OK) return 71;
    p_d3d8_wire_rt_set_req_t rts = {dev_h, rt.handle, 0u, 1u};
    p_d3d8_wire_handle_req_t rtd = {dev_h, rt.handle};
    p_d3d8_wire_clear_req_t cl_rt = {0ull, dev_h, 0u, 1u, 0xFF00EE22u, 1.0f, 0u};
    if (rpc_do(rpc, P_D3D8_OP_RT_SET, &rts, sizeof(rts), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_TEX_DESTROY, &rtd, sizeof(rtd), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl_rt, sizeof(cl_rt), &st, sizeof(st)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) != 0) return 72;
    uint8_t rt_px[4] = {0u, 0u, 0u, 0u}, bb_px[4] = {0u, 0u, 0u, 0u};
    p_d3d8_wire_readback_req_t rq_rt = {(uint64_t)(uintptr_t)rt_px, dev_h, 1u, 1u, 4u, 4u, 0u};
    p_d3d8_wire_readback_req_t rq_bb = {(uint64_t)(uintptr_t)bb_px, dev_h, 1u, 1u, 4u, 4u, bb_h};
    if (rpc_do(rpc, P_D3D8_OP_READBACK_RT, &rq_rt, sizeof(rq_rt), &st, sizeof(st)) != 0 ||
        st.status != P_D3D8_OK ||
        rpc_do(rpc, P_D3D8_OP_READBACK_RT, &rq_bb, sizeof(rq_bb), &st, sizeof(st)) != 0 ||
        st.status != P_D3D8_OK) return 73;
    if (!near_u8(rt_px[0], 0x22, 2) || !near_u8(rt_px[1], 0xEE, 2) || !near_u8(rt_px[2], 0x00, 2) ||
        !near_u8(bb_px[0], 0x20, 2) || !near_u8(bb_px[1], 0x10, 2) || !near_u8(bb_px[2], 0xFF, 2)) {
        fprintf(stderr, "pinned RT/BB mismatch rt=(%u,%u,%u) bb=(%u,%u,%u)\n",
                rt_px[0], rt_px[1], rt_px[2], bb_px[0], bb_px[1], bb_px[2]);
        return 74;
    }
    p_d3d8_wire_dev_reset_req_t rreq;
    memset(&rreq, 0, sizeof(rreq));
    rreq.dev_h = dev_h;
    rreq.pp = *pp;
    p_d3d8_wire_dev_rep_t rrep;
    if (rpc_do(rpc, P_D3D8_OP_DEV_RESET, &rreq, sizeof(rreq), &rrep, sizeof(rrep)) != 0 ||
        rrep.status != P_D3D8_OK) return 75;
    return 0;
}

static int check_decl_multistream_discard(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    static const uint32_t kDeclMs[] = {
        0x20000000u, 0x40020000u, 0x20000001u, 0x40040005u, 0xFFFFFFFFu,
    };
    p_d3d8_wire_vs_create_req_t q1 = {(uint64_t)(uintptr_t)kDeclMs, 0ull, dev_h, 5u, 0u, 0u};
    p_d3d8_wire_buf_create_req_t b0q = {dev_h, 128u, 0u, 0u, 0u, P_D3D8_POOL_DEFAULT, 0u, 0u};
    p_d3d8_wire_buf_create_req_t b1q = {dev_h, 64u, 0u, 0u, 0u, P_D3D8_POOL_DEFAULT, 0u, 0u};
    p_d3d8_wire_res_rep_t vs1, vb0, vb1;
    p_d3d8_wire_status_rep_t st;
    if (rpc_do(rpc, P_D3D8_OP_VS_CREATE, &q1, sizeof(q1), &vs1, sizeof(vs1)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_BUF_CREATE, &b0q, sizeof(b0q), &vb0, sizeof(vb0)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_BUF_CREATE, &b1q, sizeof(b1q), &vb1, sizeof(vb1)) != 0) return 80;
    float pos[18] = {-1,-1,0.5f, 0,-1,0.5f, -1,3,0.5f, 0,-1,0.5f, 2,-1,0.5f, 0,3,0.5f};
    uint32_t grn[3] = {0xFF00FF00u, 0xFF00FF00u, 0xFF00FF00u};
    uint32_t red[6] = {0u, 0u, 0u, 0xFFFF0000u, 0xFFFF0000u, 0xFFFF0000u};
    p_d3d8_wire_buf_upload_req_t u0 = {(uint64_t)(uintptr_t)pos, dev_h, vb0.handle, 0u, 72u, 0u, 0u};
    p_d3d8_wire_buf_upload_req_t u1 = {(uint64_t)(uintptr_t)grn, dev_h, vb1.handle, 0u, 12u, P_D3D8_LOCK_DISCARD, 0u};
    p_d3d8_wire_buf_upload_req_t u2 = {(uint64_t)(uintptr_t)red, dev_h, vb1.handle, 0u, 24u, P_D3D8_LOCK_DISCARD, 0u};
    p_d3d8_wire_stream_req_t s0 = {dev_h, 0u, vb0.handle, 12u}, s1 = {dev_h, 1u, vb1.handle, 4u}, sr;
    p_d3d8_wire_handle_req_t h1 = {dev_h, vs1.handle}, dh = {dev_h, 0u};
    p_d3d8_wire_clear_req_t cl = {0ull, dev_h, 0u, 1u, 0xFF000000u, 1.0f, 0u};
    p_d3d8_wire_draw_req_t d0 = {dev_h, 4u, 0u, 1u, 0u, 0u, 0u, 0u};
    p_d3d8_wire_draw_req_t d1 = {dev_h, 4u, 3u, 1u, 0u, 0u, 0u, 0u};
    int fail = set_rs(rpc, dev_h, 22u, 1u) || set_rs(rpc, dev_h, 7u, 0u) ||
               set_rs(rpc, dev_h, 27u, 0u) || set_rs(rpc, dev_h, 137u, 0u) ||
               rpc_do(rpc, P_D3D8_OP_BUF_UPLOAD, &u0, sizeof(u0), &st, sizeof(st)) ||
               rpc_do(rpc, P_D3D8_OP_BUF_UPLOAD, &u1, sizeof(u1), &st, sizeof(st)) ||
               rpc_do(rpc, P_D3D8_OP_STREAM_SET, &s0, sizeof(s0), &sr, sizeof(sr)) ||
               rpc_do(rpc, P_D3D8_OP_STREAM_SET, &s1, sizeof(s1), &sr, sizeof(sr)) ||
               rpc_do(rpc, P_D3D8_OP_VS_BIND, &h1, sizeof(h1), &st, sizeof(st)) ||
               rpc_do(rpc, P_D3D8_OP_PS_BIND, &dh, sizeof(dh), &st, sizeof(st)) ||
               rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) ||
               rpc_do(rpc, P_D3D8_OP_CLEAR, &cl, sizeof(cl), &st, sizeof(st)) ||
               rpc_do(rpc, P_D3D8_OP_DRAW_PRIM, &d0, sizeof(d0), &st, sizeof(st)) || st.status != P_D3D8_OK ||
               rpc_do(rpc, P_D3D8_OP_BUF_UPLOAD, &u2, sizeof(u2), &st, sizeof(st)) ||
               rpc_do(rpc, P_D3D8_OP_DRAW_PRIM, &d1, sizeof(d1), &st, sizeof(st)) || st.status != P_D3D8_OK ||
               rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st));
    uint8_t fb[64u * 64u * 4u];
    p_d3d8_wire_readback_req_t rq = {(uint64_t)(uintptr_t)fb, dev_h, 64u, 64u, 256u, (uint32_t)sizeof(fb), 0u};
    if (!fail && (rpc_do(rpc, P_D3D8_OP_READBACK_RT, &rq, sizeof(rq), &st, sizeof(st)) || st.status != P_D3D8_OK))
        fail = 82;
    const uint8_t *lp = &fb[(32u * 64u + 16u) * 4u], *rp = &fb[(32u * 64u + 48u) * 4u];
    if (!fail && (!near_u8(lp[1], 255, 2) || !near_u8(lp[2], 0, 2) || !near_u8(rp[1], 0, 2) || !near_u8(rp[2], 255, 2)))
        fail = 83;
    p_d3d8_wire_handle_req_t b0d = {dev_h, vb0.handle}, b1d = {dev_h, vb1.handle};
    (void)rpc_do(rpc, P_D3D8_OP_VS_DESTROY, &h1, sizeof(h1), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_BUF_DESTROY, &b0d, sizeof(b0d), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_BUF_DESTROY, &b1d, sizeof(b1d), &st, sizeof(st));
    return fail ? (fail == 1 ? 81 : fail) : 0;
}

static int check_decl_rhw_and_vs11_ffp(const bs_guest_rpc_service_v1_t *rpc, uint32_t dev_h) {
    static const uint32_t kDeclRhw[] = {0x20000000u, 0x40030000u, 0xFFFFFFFFu};
    static const uint32_t kVs[] = {P_D3D8_VS_1_1_TOKEN, 1u, 0xC00F0000u, 0x90E40000u, 0x0000FFFFu};
    p_d3d8_wire_vs_create_req_t q2 = {(uint64_t)(uintptr_t)kDeclRhw, 0ull, dev_h, 3u, 0u, 0u};
    p_d3d8_wire_vs_create_req_t q3 = {(uint64_t)(uintptr_t)kDeclRhw, (uint64_t)(uintptr_t)kVs, dev_h, 3u, 5u, 0u};
    p_d3d8_wire_res_rep_t vs2, vs3;
    p_d3d8_wire_status_rep_t st;
    if (rpc_do(rpc, P_D3D8_OP_VS_CREATE, &q2, sizeof(q2), &vs2, sizeof(vs2)) != 0 ||
        rpc_do(rpc, P_D3D8_OP_VS_CREATE, &q3, sizeof(q3), &vs3, sizeof(vs3)) != 0) return 84;
    p_d3d8_wire_tss_req_t ts[4] = {{dev_h, 0u, 1u, 2u}, {dev_h, 0u, 2u, 3u}, {dev_h, 0u, 4u, 1u}, {dev_h, 0u, 5u, 2u}};
    for (int k = 0; k < 4; ++k) (void)rpc_do(rpc, P_D3D8_OP_TSS_SET, &ts[k], sizeof(ts[k]), &st, sizeof(st));
    float rhw[12] = {-10,-10,0.5f,1, 140,-10,0.5f,1, -10,140,0.5f,1};
    float ndc[12] = {-1,-1,0.5f,1, 3,-1,0.5f,1, -1,3,0.5f,1};
    p_d3d8_wire_draw_up_req_t up2 = {(uint64_t)(uintptr_t)rhw, 0ull, dev_h, 4u, 1u, 16u, 0u, 3u, 0u, 48u, 0u, 0u};
    p_d3d8_wire_draw_up_req_t up3 = {(uint64_t)(uintptr_t)ndc, 0ull, dev_h, 4u, 1u, 16u, 0u, 3u, 0u, 48u, 0u, 0u};
    p_d3d8_wire_handle_req_t h2 = {dev_h, vs2.handle}, h3 = {dev_h, vs3.handle}, dh = {dev_h, 0u};
    p_d3d8_wire_clear_req_t cl = {0ull, dev_h, 0u, 1u, 0xFF000000u, 1.0f, 0u};
    uint8_t px[4] = {0u, 0u, 0u, 0u};
    int rc = 0;
    if (set_rs(rpc, dev_h, 60u, 0xFF336699u) || rpc_do(rpc, P_D3D8_OP_VS_BIND, &h2, sizeof(h2), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl, sizeof(cl), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_DRAW_PRIM_UP, &up2, sizeof(up2), &st, sizeof(st)) || st.status != P_D3D8_OK ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) || readback_center(rpc, dev_h, px) ||
        !near_u8(px[0], 0x99, 2) || !near_u8(px[1], 0x66, 2) || !near_u8(px[2], 0x33, 2)) rc = 85;
    if (!rc && (set_rs(rpc, dev_h, 60u, 0xFFCC4488u) ||
        rpc_do(rpc, P_D3D8_OP_VS_BIND, &h3, sizeof(h3), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_SCENE_BEGIN, &dh, sizeof(dh), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_CLEAR, &cl, sizeof(cl), &st, sizeof(st)) ||
        rpc_do(rpc, P_D3D8_OP_DRAW_PRIM_UP, &up3, sizeof(up3), &st, sizeof(st)) || st.status != P_D3D8_OK ||
        rpc_do(rpc, P_D3D8_OP_SCENE_END, &dh, sizeof(dh), &st, sizeof(st)) || readback_center(rpc, dev_h, px) ||
        !near_u8(px[0], 0x88, 2) || !near_u8(px[1], 0x44, 2) || !near_u8(px[2], 0xCC, 2))) rc = 86;
    (void)rpc_do(rpc, P_D3D8_OP_VS_DESTROY, &h2, sizeof(h2), &st, sizeof(st));
    (void)rpc_do(rpc, P_D3D8_OP_VS_DESTROY, &h3, sizeof(h3), &st, sizeof(st));
    return rc;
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
    clobber_stack_frame();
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
    cr.pp.bb_width = 64u;
    cr.pp.bb_height = 64u;
    cr.pp.bb_format = P_D3D8_FMT_A8R8G8B8;
    cr.pp.windowed = 1u;
    cr.pp.auto_ds = 1u;
    cr.pp.auto_ds_fmt = P_D3D8_FMT_D24S8;
    p_d3d8_wire_dev_rep_t dev;
    int rc = (rpc_do(rpc, P_D3D8_OP_DEV_CREATE, &cr, sizeof(cr), &dev, sizeof(dev)) == 0 &&
              dev.status == P_D3D8_OK) ? 0 : 4;
    if (rc == 0) rc = check_clear_and_xyzrhw(rpc, dev.dev_h);
    if (rc == 0) rc = check_custom_shader_draw(rpc, dev.dev_h);
    if (rc == 0) rc = check_state_blocks(rpc, dev.dev_h);
    if (rc == 0) rc = check_3d_lit_tex_fan(rpc, dev.dev_h);
    if (rc == 0) rc = check_proc_and_patch(rpc, dev.dev_h);
    if (rc == 0) rc = check_unbound_draw_and_sc_lifecycle(rpc, dev.dev_h, &cr.pp);
    if (rc == 0) rc = check_pinned_rt_and_bb_readback(rpc, dev.dev_h, dev.bb_h, &cr.pp);
    if (rc == 0) rc = check_decl_multistream_discard(rpc, dev.dev_h);
    if (rc == 0) rc = check_decl_rhw_and_vs11_ffp(rpc, dev.dev_h);
    p_d3d8_wire_handle_req_t dh = {dev.dev_h, 0u};
    p_d3d8_wire_status_rep_t st;
    if (dev.dev_h) (void)rpc_do(rpc, P_D3D8_OP_DEV_DESTROY, &dh, sizeof(dh), &st, sizeof(st));
    bs_host_destroy(host);
    if (rc != 0) {
        fprintf(stderr, "[FAIL] test_p_d3d8_kind6_gpu rc=%d\n", rc);
        return rc;
    }
    printf("[PASS] test_p_d3d8_kind6_gpu (Clear, XYZRHW blend, vs_1_1/ps_1_1, SB, 3D lit+tex fan, patch)\n");
    return 0;
}
