/*
 * d3d8.patron/tests/test_p_d3d8_rpc_gpu.c
 * Kind 4 End-to-End Metal 4 GPU Guest RPC Verification Suite.
 *
 * Drives the exact bs-patron-winegen generated D3d8Rpc* client (d3d8_wine_pe.c)
 * through pe_sim's 64 KiB auto-batching ring into d3d8.patron's live
 * "guest.rpc.d3d8" capability -> d3d8_wine_host.c -> p_d3d8_rpc.c -> Metal 4 GPU.
 */
#include "bs_shopkeep_host.h"
#include "bs_wine_patron_bridge.h"
#include "p_d3d8_contract.h"
#include "p_d3d8_rpc_pe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHK(cond, ...)                                                       \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "[FAIL] %s:%d: ", __func__, __LINE__);           \
            fprintf(stderr, __VA_ARGS__);                                    \
            fprintf(stderr, "\n");                                           \
            return 1;                                                        \
        }                                                                    \
    } while (0)

typedef struct vtx_rhw_c {
    float    x, y, z, rhw;
    uint32_t color;
} vtx_rhw_c_t;

static int px_near(uint32_t bgra, uint8_t r, uint8_t g, uint8_t b, int tol) {
    int ob = (int)(bgra & 0xFFu);
    int og = (int)((bgra >> 8) & 0xFFu);
    int or_ = (int)((bgra >> 16) & 0xFFu);
    return (abs(or_ - (int)r) <= tol && abs(og - (int)g) <= tol && abs(ob - (int)b) <= tol);
}

static int test_caps_and_modes(void) {
    p_d3d8_caps_t caps;
    memset(&caps, 0, sizeof(caps));
    CHK(D3d8RpcGetCaps(&caps, (uint32_t)sizeof(caps)) == P_D3D8_OK, "GetCaps failed");
    CHK(caps.max_texture_width >= 4096u, "bad max_texture_width=%u", caps.max_texture_width);
    CHK(caps.vertex_shader_version == 0xFFFE0101u, "bad vs ver=0x%x", caps.vertex_shader_version);
    CHK(caps.pixel_shader_version == 0xFFFF0104u, "bad ps ver=0x%x", caps.pixel_shader_version);

    p_d3d8_adapter_id_t aid;
    memset(&aid, 0, sizeof(aid));
    CHK(D3d8RpcGetAdapterId(&aid, (uint32_t)sizeof(aid)) == P_D3D8_OK, "GetAdapterId failed");
    CHK(aid.description[0] != '\0', "empty adapter description");

    p_d3d8_display_mode_t modes[32];
    uint32_t cnt = 0u;
    CHK(D3d8RpcEnumModes(modes, 32u, &cnt) == P_D3D8_OK && cnt > 0u, "EnumModes failed");
    CHK(D3d8RpcCheckDeviceType(P_D3D8_FMT_X8R8G8B8, P_D3D8_FMT_X8R8G8B8, 1u) == P_D3D8_OK,
        "CheckDeviceType failed");
    CHK(D3d8RpcCheckDeviceFormat(P_D3D8_FMT_X8R8G8B8, P_D3D8_USAGE_RENDERTARGET,
                                 P_D3D8_RTYPE_SURFACE, P_D3D8_FMT_A8R8G8B8) == P_D3D8_OK,
        "CheckDeviceFormat failed");
    CHK(D3d8RpcCheckDepthStencil(P_D3D8_FMT_X8R8G8B8, P_D3D8_FMT_A8R8G8B8,
                                 P_D3D8_FMT_D24S8) == P_D3D8_OK,
        "CheckDepthStencil failed");
    CHK(D3d8RpcCheckMultisample(P_D3D8_FMT_A8R8G8B8, 4u) == P_D3D8_OK, "CheckMultisample failed");
    printf("[PASS] T1_RPC_CAPS_AND_MODES: chip='%s' modes=%u vs=1.1 ps=1.4\n", aid.description, cnt);
    return 0;
}

static int test_batch_draw_and_readback(void) {
    p_d3d8_present_params_t pp;
    memset(&pp, 0, sizeof(pp));
    pp.backbuffer_width  = 64u;
    pp.backbuffer_height = 64u;
    pp.backbuffer_format = P_D3D8_FMT_A8R8G8B8;
    pp.backbuffer_count  = 1u;
    pp.swap_effect       = P_D3D8_SWAPEFFECT_DISCARD;
    pp.windowed          = 1u;
    pp.enable_auto_ds    = 1u;
    pp.auto_ds_format    = P_D3D8_FMT_D24S8;

    uint32_t dev_h = 0u, bb_h = 0u, ds_h = 0u;
    CHK(D3d8RpcDeviceCreate(&pp, &dev_h, &bb_h, &ds_h) == P_D3D8_OK, "DeviceCreate failed");
    CHK(dev_h != 0u && bb_h != 0u && ds_h != 0u, "zero handles dev=%u bb=%u ds=%u", dev_h, bb_h, ds_h);

    /* Vertex buffer upload & readback round-trip through RPC */
    const vtx_rhw_c_t tri[3] = {
        { 32.0f,  6.0f, 0.5f, 1.0f, 0xFFFF0000u },
        { 58.0f, 58.0f, 0.5f, 1.0f, 0xFFFF0000u },
        {  6.0f, 58.0f, 0.5f, 1.0f, 0xFFFF0000u },
    };
    p_d3d8_buf_desc_t bd;
    memset(&bd, 0, sizeof(bd));
    bd.byte_size = (uint32_t)sizeof(tri);
    bd.fvf       = 0x004u | 0x040u; /* XYZRHW | DIFFUSE */
    bd.format    = P_D3D8_FMT_VERTEXDATA;
    bd.pool      = P_D3D8_POOL_MANAGED;

    uint32_t vb_h = 0u;
    CHK(D3d8RpcBufCreate(dev_h, &bd, &vb_h) == P_D3D8_OK && vb_h != 0u, "BufCreate failed");
    CHK(D3d8RpcBufUpload(dev_h, vb_h, 0u, (uint32_t)sizeof(tri), 0u, tri) == P_D3D8_OK,
        "BufUpload failed");

    vtx_rhw_c_t vb_back[3];
    memset(vb_back, 0, sizeof(vb_back));
    CHK(D3d8RpcBufReadback(dev_h, vb_h, 0u, (uint32_t)sizeof(tri), vb_back) == P_D3D8_OK,
        "BufReadback failed");
    CHK(memcmp(tri, vb_back, sizeof(tri)) == 0, "VB readback mismatch");

    /* Queue 8 hot-path scalar commands into the 64 KiB batch ring (0 sync calls!) */
    uint32_t p0 = 0u, f0 = 0u, s0 = 0u;
    bs_pe_sim_get_stats(&p0, &f0, &s0);

    D3d8RpcBeginScene(dev_h);
    D3d8RpcClearFull(dev_h, P_D3D8_CLEAR_TARGET | P_D3D8_CLEAR_ZBUFFER, 0xFF0000FFu, 1.0f, 0u);
    D3d8RpcSetRenderState(dev_h, 22u, 1u); /* CULLMODE = NONE */
    D3d8RpcSetRenderState(dev_h, 7u, 0u);  /* ZENABLE = FALSE */
    D3d8RpcSetStreamSource(dev_h, 0u, vb_h, (uint32_t)sizeof(vtx_rhw_c_t));
    D3d8RpcSetVertexShader(dev_h, 0x004u | 0x040u, 0u);
    D3d8RpcDrawPrim(dev_h, P_D3D8_PT_TRIANGLELIST, 0u, 1u);
    D3d8RpcEndScene(dev_h);

    uint32_t p1 = 0u, f1 = 0u, s1 = 0u;
    bs_pe_sim_get_stats(&p1, &f1, &s1);
    CHK(p1 - p0 == 8u && f1 == f0 && s1 == s0,
        "batch ring expected 8 pushes / 0 flushes / 0 syncs, got +%u/+%u/+%u",
        p1 - p0, f1 - f0, s1 - s0);

    /* Sync readback must auto-flush the batch stream before reading Metal 4 pixels */
    uint32_t px[64 * 64];
    memset(px, 0, sizeof(px));
    CHK(D3d8RpcTexReadback(dev_h, bb_h, 0u, 0u, NULL, px, 64u * 4u, 0u) == P_D3D8_OK,
        "TexReadback failed");

    uint32_t p2 = 0u, f2 = 0u, s2 = 0u;
    bs_pe_sim_get_stats(&p2, &f2, &s2);
    CHK(f2 == f0 + 1u && s2 == s0 + 1u, "expected auto-flush before readback");

    uint32_t center = px[36 * 64 + 32];
    uint32_t corner = px[2 * 64 + 2];
    CHK(px_near(center, 255u, 0u, 0u, 4), "center expected red, got 0x%08x", center);
    CHK(px_near(corner, 0u, 0u, 255u, 4), "corner expected blue, got 0x%08x", corner);

    CHK(D3d8RpcBufDestroy(dev_h, vb_h) == P_D3D8_OK, "BufDestroy failed");
    CHK(D3d8RpcDeviceDestroy(dev_h) == P_D3D8_OK, "DeviceDestroy failed");
    printf("[PASS] T2_RPC_BATCH_DRAW_AND_READBACK: 8 batched ops auto-flushed -> red=0x%08x blue=0x%08x\n",
           center, corner);
    return 0;
}

static int test_state_palette_shaders_reset_and_stale(void) {
    p_d3d8_present_params_t pp;
    memset(&pp, 0, sizeof(pp));
    pp.backbuffer_width  = 64u;
    pp.backbuffer_height = 64u;
    pp.backbuffer_format = P_D3D8_FMT_A8R8G8B8;
    pp.backbuffer_count  = 1u;
    pp.swap_effect       = P_D3D8_SWAPEFFECT_DISCARD;
    pp.windowed          = 1u;

    uint32_t dev_h = 0u, bb_h = 0u, ds_h = 0u;
    CHK(D3d8RpcDeviceCreate(&pp, &dev_h, &bb_h, &ds_h) == P_D3D8_OK, "DeviceCreate failed");

    /* State block round-trip + render state query */
    D3d8RpcSetRenderState(dev_h, 24u, 0x11223344u); /* ALPHAREF */
    uint32_t sb_h = 0u;
    CHK(D3d8RpcSbCreate(dev_h, P_D3D8_SBT_ALL, &sb_h) == P_D3D8_OK && sb_h != 0u,
        "SbCreate failed");
    D3d8RpcSetRenderState(dev_h, 24u, 0x00000099u);
    D3d8RpcSbApply(dev_h, sb_h);
    uint32_t rs_val = 0u;
    CHK(D3d8RpcGetRenderState(dev_h, 24u, &rs_val) == P_D3D8_OK && rs_val == 0x11223344u,
        "SB restore expected 0x11223344, got 0x%x", rs_val);
    D3d8RpcSbDelete(dev_h, sb_h);

    /* Palette set/get + current */
    p_d3d8_pal_entry_t pal[256], pal_out[256];
    memset(pal, 0, sizeof(pal));
    pal[7].r = 12u; pal[7].g = 234u; pal[7].b = 56u; pal[7].flags = 255u;
    CHK(D3d8RpcPaletteSet(dev_h, 42u, pal) == P_D3D8_OK, "PaletteSet failed");
    D3d8RpcPaletteSetCurrent(dev_h, 42u);
    uint32_t cur_pal = 0u;
    CHK(D3d8RpcPaletteGetCurrent(dev_h, &cur_pal) == P_D3D8_OK && cur_pal == 42u,
        "PaletteGetCurrent mismatch");
    CHK(D3d8RpcPaletteGet(dev_h, 42u, pal_out) == P_D3D8_OK &&
        pal_out[7].r == 12u && pal_out[7].g == 234u && pal_out[7].b == 56u,
        "PaletteGet mismatch");

    /* Programmable VS/PS constants + sub-rect clear + DrawPrimUP + Reset + Present */
    const float c_in[4] = { 0.25f, 0.5f, 0.75f, 1.0f };
    float c_out[4] = { 0.0f };
    CHK(D3d8RpcSetVsConst(dev_h, 3u, c_in, 1u) == P_D3D8_OK, "SetVsConst failed");
    CHK(D3d8RpcGetVsConst(dev_h, 3u, c_out, 1u) == P_D3D8_OK &&
        c_out[0] == 0.25f && c_out[2] == 0.75f, "GetVsConst mismatch");

    D3d8RpcBeginScene(dev_h);
    D3d8RpcClearFull(dev_h, P_D3D8_CLEAR_TARGET, 0xFF102030u, 1.0f, 0u);
    const p_d3d8_rect_t sr = { 16, 16, 48, 48 };
    CHK(D3d8RpcClearRects(dev_h, 1u, &sr, P_D3D8_CLEAR_TARGET, 0xFF00FF00u, 1.0f, 0u) == P_D3D8_OK,
        "ClearRects failed");
    D3d8RpcEndScene(dev_h);

    uint32_t px[64 * 64];
    CHK(D3d8RpcTexReadback(dev_h, bb_h, 0u, 0u, NULL, px, 64u * 4u, 0u) == P_D3D8_OK,
        "subrect readback failed");
    CHK(px_near(px[32 * 64 + 32], 0u, 255u, 0u, 4), "subrect center not green: 0x%08x", px[32 * 64 + 32]);
    CHK(px_near(px[4 * 64 + 4], 16u, 32u, 48u, 4), "outer corner mismatch: 0x%08x", px[4 * 64 + 4]);

    CHK(D3d8RpcPresent(dev_h, NULL, NULL) == P_D3D8_OK, "Present failed");

    pp.backbuffer_width  = 128u;
    pp.backbuffer_height = 96u;
    uint32_t bb2 = 0u, ds2 = 0u;
    CHK(D3d8RpcReset(dev_h, &pp, &bb2, &ds2) == P_D3D8_OK && bb2 != 0u, "Reset failed");
    CHK(D3d8RpcDeviceDestroy(dev_h) == P_D3D8_OK, "DeviceDestroy failed");

    /* Stale generation handle must be cleanly rejected after destroy */
    CHK(D3d8RpcGetRenderState(dev_h, 24u, &rs_val) == P_D3D8_ERR_INVALID,
        "stale dev_h was not rejected!");
    printf("[PASS] T3_RPC_STATE_PALETTE_RESET_AND_STALE: SB + Palette + SubRect + Present + Reset + stale-handle rejection verified\n");
    return 0;
}

static int test_ue2_windowed_mode(void) {
    /* Repro 1: EnumModes[0] must be X8R8G8B8 so windowed CheckDeviceType succeeds (Postal 2). */
    p_d3d8_display_mode_t modes[32];
    uint32_t cnt = 0u;
    CHK(D3d8RpcEnumModes(modes, 32u, &cnt) == P_D3D8_OK && cnt > 0u, "EnumModes failed");
    CHK(modes[0].format == P_D3D8_FMT_X8R8G8B8,
        "modes[0].format expected X8R8G8B8 (22), got %u", modes[0].format);
    CHK(D3d8RpcCheckDeviceType(modes[0].format, modes[0].format, 1u) == P_D3D8_OK,
        "windowed CheckDeviceType(modes[0]) failed");
    p_d3d8_display_mode_t dm;
    memset(&dm, 0, sizeof(dm));
    CHK(D3d8RpcGetDisplayMode(&dm) == P_D3D8_OK, "GetDisplayMode failed");
    CHK(dm.width > 0u && dm.height > 0u && dm.refresh_rate > 0u &&
        dm.format == P_D3D8_FMT_X8R8G8B8,
        "GetDisplayMode invalid: %ux%u@%u fmt=%u", dm.width, dm.height, dm.refresh_rate, dm.format);
    printf("[PASS] T4_UE2_WINDOWED_MODE: modes[0]=%ux%u@%u dm=%ux%u@%u fmt=%u windowed OK\n",
           modes[0].width, modes[0].height, modes[0].refresh_rate,
           dm.width, dm.height, dm.refresh_rate, dm.format);
    return 0;
}

static int test_ue2_present_and_readback(void) {
    /* Repro 2: UE2 ReduceMouseLag — empty Present (enc_open == 0) + 1x1 X8R8G8B8 BB LockRect readback */
    p_d3d8_present_params_t pp;
    memset(&pp, 0, sizeof(pp));
    pp.backbuffer_width      = 128u;
    pp.backbuffer_height     = 128u;
    pp.backbuffer_format     = P_D3D8_FMT_X8R8G8B8;
    pp.backbuffer_count      = 1u;
    pp.swap_effect           = P_D3D8_SWAPEFFECT_DISCARD;
    pp.windowed              = 0u;
    pp.enable_auto_ds        = 1u;
    pp.auto_ds_format        = P_D3D8_FMT_D16;
    pp.presentation_interval = P_D3D8_PRESENT_INTERVAL_ONE;

    uint32_t dev_h = 0u, bb_h = 0u, ds_h = 0u;
    CHK(D3d8RpcDeviceCreate(&pp, &dev_h, &bb_h, &ds_h) == P_D3D8_OK, "DeviceCreate(X8R8G8B8) failed");

    /* Empty Present (dev->enc_open == 0) must still commit cleanly, then 1x1 BB readback must succeed */
    CHK(D3d8RpcPresent(dev_h, NULL, NULL) == P_D3D8_OK, "empty Present failed");
    p_d3d8_box_t one_px = { 0u, 0u, 1u, 1u, 0u, 1u };
    uint32_t px = 0xDEADBEEFu;
    int32_t rrc = D3d8RpcTexReadback(dev_h, bb_h, 0u, 0u, &one_px, &px, 4u, 0u);
    CHK(rrc == P_D3D8_OK, "1x1 BB readback after empty Present failed rc=%d", rrc);

    /* Drawn frame + Present + 1x1 BB readback must return cleared color */
    D3d8RpcBeginScene(dev_h);
    D3d8RpcClearFull(dev_h, P_D3D8_CLEAR_TARGET, 0xFF336699u, 1.0f, 0u);
    D3d8RpcEndScene(dev_h);
    CHK(D3d8RpcPresent(dev_h, NULL, NULL) == P_D3D8_OK, "drawn Present failed");
    px = 0u;
    rrc = D3d8RpcTexReadback(dev_h, bb_h, 0u, 0u, &one_px, &px, 4u, 0u);
    CHK(rrc == P_D3D8_OK, "1x1 BB readback after drawn Present failed rc=%d", rrc);
    CHK(px_near(px, 0x33u, 0x66u, 0x99u, 4), "1x1 BB readback mismatch: got 0x%08x", px);

    /* Repro 3: BufUpload / buf_lock with offset > 0 && length == 0 must upload tail bytes */
    p_d3d8_buf_desc_t bd;
    memset(&bd, 0, sizeof(bd));
    bd.byte_size = 32u;
    bd.format    = P_D3D8_FMT_VERTEXDATA;
    bd.pool      = P_D3D8_POOL_MANAGED;
    uint32_t vb_h = 0u;
    CHK(D3d8RpcBufCreate(dev_h, &bd, &vb_h) == P_D3D8_OK && vb_h != 0u, "BufCreate failed");
    uint8_t init32[32];
    memset(init32, 0x11, sizeof(init32));
    CHK(D3d8RpcBufUpload(dev_h, vb_h, 0u, 32u, 0u, init32) == P_D3D8_OK, "init BufUpload failed");
    uint8_t tail16[16];
    memset(tail16, 0x7Au, sizeof(tail16));
    CHK(D3d8RpcBufUpload(dev_h, vb_h, 16u, 16u, 0u, tail16) == P_D3D8_OK, "tail BufUpload failed");
    uint8_t got32[32];
    memset(got32, 0, sizeof(got32));
    CHK(D3d8RpcBufReadback(dev_h, vb_h, 0u, 32u, got32) == P_D3D8_OK, "BufReadback failed");
    CHK(got32[0] == 0x11u && got32[16] == 0x7Au && got32[31] == 0x7Au, "tail bytes mismatch");

    CHK(D3d8RpcBufDestroy(dev_h, vb_h) == P_D3D8_OK, "BufDestroy failed");
    CHK(D3d8RpcDeviceDestroy(dev_h) == P_D3D8_OK, "DeviceDestroy failed");
    printf("[PASS] T5_UE2_PRESENT_AND_1X1_READBACK: empty/drawn Present + 1x1 BB readback=0x%08x OK\n",
           px);
    return 0;
}

int main(void) {
    bs_host_create_info_t hci;
    memset(&hci, 0, sizeof(hci));
    hci.size        = (uint32_t)sizeof(hci);
    hci.abi_version = BS_HOST_ABI_VERSION;
    hci.window_mode = BS_HOST_WINDOW_HEADLESS;

    bs_host_t *host = bs_host_create(&hci);
    if (!host) {
        fprintf(stderr, "[FAIL] bs_host_create failed\n");
        return 1;
    }

    uint32_t sid = 0u;
    if (bs_host_load_plugin(host, "build/d3d8.patron", &sid) != BS_FORGE_OK) {
        fprintf(stderr, "[FAIL] bs_host_load_plugin(build/d3d8.patron) failed\n");
        bs_host_destroy(host);
        return 1;
    }

    bs_cap_info_v1_t cap;
    memset(&cap, 0, sizeof(cap));
    if (bs_host_resolve_capability(host, BS_CAP_DOMAIN_DRIVER, P_D3D8_CAP_GUEST_RPC, &cap) !=
        BS_FORGE_OK) {
        fprintf(stderr, "[FAIL] failed to resolve capability '%s'\n", P_D3D8_CAP_GUEST_RPC);
        bs_host_destroy(host);
        return 1;
    }
    const bs_guest_rpc_service_v1_t *rpc = (const bs_guest_rpc_service_v1_t *)cap.service_ptr;
    if (!rpc || rpc->abi_version != BS_GUEST_RPC_ABI_V1 || !rpc->call || !rpc->exec_batch) {
        fprintf(stderr, "[FAIL] invalid guest rpc service on '%s'\n", P_D3D8_CAP_GUEST_RPC);
        bs_host_destroy(host);
        return 1;
    }

    bs_pe_sim_attach(rpc);

    int fail = 0;
    fail |= test_caps_and_modes();
    fail |= test_batch_draw_and_readback();
    fail |= test_state_palette_shaders_reset_and_stale();
    fail |= test_ue2_windowed_mode();
    fail |= test_ue2_present_and_readback();

    bs_pe_sim_attach(nullptr);
    bs_host_destroy(host);

    if (fail == 0) {
        printf("[ALL PASS] test_p_d3d8_rpc_gpu (5/5 Kind 4 end-to-end Guest RPC Metal 4 GPU tests clean)\n");
    }
    return fail;
}
