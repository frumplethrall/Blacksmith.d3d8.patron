/*
 * d3d8.patron/tests/test_p_d3d8_pipe_gpu.c
 * Kind #2 Real Metal 4 GPU Verification Suite for d3d8.patron:
 *   - Offline AOT AIR library + Smelter FAN_IB/CLEAR kernel load
 *   - Pure-C23 D3DVSD decl + vs.1.0/1.1 & ps.1.0-1.4 bytecode validation/decoding
 *   - Specialized Metal 4 PSO (function constants), DS, and Sampler cache + dedup
 *
 * Run strictly AFTER `make audit` under MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1.
 */
#include "bs_shopkeep_host.h"
#include "p_d3d8_contract.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* D3DVSD helper macros matching official DirectX 8.1 SDK */
#define VSD_STREAM(n)     ((1u << 29) | ((n) & 0xFu))
#define VSD_REG(reg, dt)  ((2u << 29) | (((dt) & 0xFu) << 16) | ((reg) & 0x1Fu))
#define VSD_END           0xFFFFFFFFu

/* SM1.x operand token builders */
#define SM1_DST(rtype, idx, mask) \
    (0x80000000u | (((rtype) & 7u) << 28) | (((rtype) & 0x18u) << 8) | \
     (((mask) & 0xFu) << 16) | ((idx) & 0x7FFu))
#define SM1_SRC(rtype, idx, swz, mod) \
    (0x80000000u | (((rtype) & 7u) << 28) | (((rtype) & 0x18u) << 8) | \
     (((mod) & 0xFu) << 24) | (((swz) & 0xFFu) << 16) | ((idx) & 0x7FFu))
#define SM1_SRC_REL(rtype, idx, swz) (SM1_SRC((rtype), (idx), (swz), 0u) | (1u << 13))

static uint32_t f32_bits(float v) {
    uint32_t u = 0u;
    memcpy(&u, &v, sizeof(u));
    return u;
}

static void test_t1_aot_and_smelter(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    p_d3d8_pipe_stats_t st;
    memset(&st, 0, sizeof(st));
    assert(svc->get_pipe_stats(dev, &st) == P_D3D8_OK);
    assert(st.ffp_lib_ready == 1u);
    assert(st.clear_lib_ready == 1u);
    assert(st.fan_cpso_ready == 1u);
    printf("[PASS] T1_AOT_AND_SMELTER: ffp_lib=%u clear_lib=%u fan_cpso=%u\n",
           st.ffp_lib_ready, st.clear_lib_ready, st.fan_cpso_ready);
}

static void test_t2_vs_validation(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    const uint32_t decl[] = {
        VSD_STREAM(0u),
        VSD_REG(0u, 2u), /* POSITION = FLOAT3 */
        VSD_REG(5u, 4u), /* DIFFUSE  = D3DCOLOR */
        VSD_END
    };
    /* Declaration-only fixed-function VS */
    uint32_t h_ffp = svc->vs_create(dev, decl, 4u, nullptr, 0u);
    assert(h_ffp != 0u);

    /* Valid vs.1.1: m4x4 oPos, v0, c0; mov oD0, v5; mov a0.x, v0.x; mov oT0, c0[a0.x] */
    const uint32_t vs_ok[] = {
        0xFFFE0101u,
        20u, SM1_DST(4u, 0u, 0xFu), SM1_SRC(1u, 0u, 0xE4u, 0u), SM1_SRC(2u, 0u, 0xE4u, 0u),
        1u,  SM1_DST(5u, 0u, 0xFu), SM1_SRC(1u, 5u, 0xE4u, 0u),
        1u,  SM1_DST(3u, 0u, 0x1u), SM1_SRC(1u, 0u, 0x00u, 0u),
        1u,  SM1_DST(6u, 0u, 0xFu), SM1_SRC_REL(2u, 0u, 0xE4u),
        0x0000FFFFu
    };
    uint32_t h_vs = svc->vs_create(dev, decl, 4u, vs_ok, (uint32_t)(sizeof(vs_ok) / 4u));
    assert(h_vs != 0u);

    /* Reject: never writes oPos */
    const uint32_t vs_no_pos[] = {
        0xFFFE0101u,
        1u, SM1_DST(5u, 0u, 0xFu), SM1_SRC(1u, 5u, 0xE4u, 0u),
        0x0000FFFFu
    };
    assert(svc->vs_create(dev, decl, 4u, vs_no_pos, (uint32_t)(sizeof(vs_no_pos) / 4u)) == 0u);

    /* Reject: reads unwritten r0 */
    const uint32_t vs_uninit_r0[] = {
        0xFFFE0101u,
        1u, SM1_DST(4u, 0u, 0xFu), SM1_SRC(0u, 0u, 0xE4u, 0u),
        0x0000FFFFu
    };
    assert(svc->vs_create(dev, decl, 4u, vs_uninit_r0, (uint32_t)(sizeof(vs_uninit_r0) / 4u)) == 0u);

    /* Reject: two distinct constants in one instruction */
    const uint32_t vs_two_c[] = {
        0xFFFE0101u,
        2u, SM1_DST(4u, 0u, 0xFu), SM1_SRC(2u, 0u, 0xE4u, 0u), SM1_SRC(2u, 1u, 0xE4u, 0u),
        0x0000FFFFu
    };
    assert(svc->vs_create(dev, decl, 4u, vs_two_c, (uint32_t)(sizeof(vs_two_c) / 4u)) == 0u);

    /* Reject: vs.1.0 using a0 */
    const uint32_t vs10_a0[] = {
        0xFFFE0100u,
        1u, SM1_DST(3u, 0u, 0x1u), SM1_SRC(1u, 0u, 0x00u, 0u),
        1u, SM1_DST(4u, 0u, 0xFu), SM1_SRC(1u, 0u, 0xE4u, 0u),
        0x0000FFFFu
    };
    assert(svc->vs_create(dev, decl, 4u, vs10_a0, (uint32_t)(sizeof(vs10_a0) / 4u)) == 0u);

    p_d3d8_pipe_stats_t st;
    assert(svc->get_pipe_stats(dev, &st) == P_D3D8_OK && st.vs_live == 2u);
    svc->vs_destroy(dev, h_ffp);
    svc->vs_destroy(dev, h_vs);
    assert(svc->get_pipe_stats(dev, &st) == P_D3D8_OK && st.vs_live == 0u);
    printf("[PASS] T2_VS_VALIDATION: decl-only + vs.1.1 + 4 negative rules verified\n");
}

static void test_t3_ps_validation(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    /* Valid ps.1.1: def c0; tex t0; mul r0, t0, v0; add_sat r0, r0, c0 */
    const uint32_t ps11_ok[] = {
        0xFFFF0101u,
        81u, SM1_DST(2u, 0u, 0xFu), f32_bits(0.5f), f32_bits(0.25f), f32_bits(1.0f), f32_bits(1.0f),
        66u, SM1_DST(3u, 0u, 0xFu),
        5u,  SM1_DST(0u, 0u, 0xFu), SM1_SRC(3u, 0u, 0xE4u, 0u), SM1_SRC(1u, 0u, 0xE4u, 0u),
        2u,  SM1_DST(0u, 0u, 0xFu) | (1u << 20), SM1_SRC(0u, 0u, 0xE4u, 0u), SM1_SRC(2u, 0u, 0xE4u, 0u),
        0x0000FFFFu
    };
    uint32_t h11 = svc->ps_create(dev, ps11_ok, (uint32_t)(sizeof(ps11_ok) / 4u));
    assert(h11 != 0u);

    /* Valid ps.1.4 with phase marker: texld r0, t0; phase; texld r1, r0; mul r0, r1, v0 */
    const uint32_t ps14_ok[] = {
        0xFFFF0104u,
        66u, SM1_DST(0u, 0u, 0xFu), SM1_SRC(3u, 0u, 0xE4u, 0u),
        0x0000FFFDu,
        66u, SM1_DST(0u, 1u, 0xFu), SM1_SRC(0u, 0u, 0xE4u, 0u),
        5u,  SM1_DST(0u, 0u, 0xFu), SM1_SRC(0u, 1u, 0xE4u, 0u), SM1_SRC(1u, 0u, 0xE4u, 0u),
        0x0000FFFFu
    };
    uint32_t h14 = svc->ps_create(dev, ps14_ok, (uint32_t)(sizeof(ps14_ok) / 4u));
    assert(h14 != 0u);

    /* Reject: never writes r0 */
    const uint32_t ps_no_r0[] = {
        0xFFFF0101u,
        1u, SM1_DST(0u, 1u, 0xFu), SM1_SRC(1u, 0u, 0xE4u, 0u),
        0x0000FFFFu
    };
    assert(svc->ps_create(dev, ps_no_r0, (uint32_t)(sizeof(ps_no_r0) / 4u)) == 0u);

    /* Reject: reads t0 without tex t0 */
    const uint32_t ps_no_tex[] = {
        0xFFFF0101u,
        1u, SM1_DST(0u, 0u, 0xFu), SM1_SRC(3u, 0u, 0xE4u, 0u),
        0x0000FFFFu
    };
    assert(svc->ps_create(dev, ps_no_tex, (uint32_t)(sizeof(ps_no_tex) / 4u)) == 0u);

    /* Reject: ps.1.4 reads v0 in phase 1 */
    const uint32_t ps14_v0_p1[] = {
        0xFFFF0104u,
        1u, SM1_DST(0u, 0u, 0xFu), SM1_SRC(1u, 0u, 0xE4u, 0u),
        0x0000FFFDu,
        1u, SM1_DST(0u, 0u, 0xFu), SM1_SRC(0u, 0u, 0xE4u, 0u),
        0x0000FFFFu
    };
    assert(svc->ps_create(dev, ps14_v0_p1, (uint32_t)(sizeof(ps14_v0_p1) / 4u)) == 0u);

    /* Reject: ps.1.4 two texld to r0 in same phase */
    const uint32_t ps14_dup_texld[] = {
        0xFFFF0104u,
        66u, SM1_DST(0u, 0u, 0xFu), SM1_SRC(3u, 0u, 0xE4u, 0u),
        66u, SM1_DST(0u, 0u, 0xFu), SM1_SRC(3u, 1u, 0xE4u, 0u),
        0x0000FFFFu
    };
    assert(svc->ps_create(dev, ps14_dup_texld, (uint32_t)(sizeof(ps14_dup_texld) / 4u)) == 0u);

    p_d3d8_pipe_stats_t st;
    assert(svc->get_pipe_stats(dev, &st) == P_D3D8_OK && st.ps_live == 2u);
    svc->ps_destroy(dev, h11);
    svc->ps_destroy(dev, h14);
    assert(svc->get_pipe_stats(dev, &st) == P_D3D8_OK && st.ps_live == 0u);
    printf("[PASS] T3_PS_VALIDATION: ps.1.1 + ps.1.4 phase + 4 negative rules verified\n");
}

static void test_t4_specialized_psos_and_dedup(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    p_d3d8_pipe_warmup_t w;
    memset(&w, 0, sizeof(w));
    w.kind             = 0u; /* FFP */
    w.color_fmt        = P_D3D8_FMT_A8R8G8B8;
    w.depth_fmt        = P_D3D8_FMT_D24S8;
    w.sample_count     = 1u;
    w.blend_enable     = 1u;
    w.src_blend        = 5u; /* SRCALPHA */
    w.dst_blend        = 6u; /* INVSRCALPHA */
    w.blend_op         = 1u; /* ADD */
    w.color_write_mask = 0xFu;
    w.active_stages    = 2u;
    w.alpha_func       = 5u; /* GREATER */
    w.z_enable         = 1u;
    w.z_write          = 1u;
    w.z_func           = 4u; /* LESSEQUAL */
    w.min_filter       = 3u; /* ANISOTROPIC */
    w.mag_filter       = 2u; /* LINEAR */
    w.mip_filter       = 2u; /* LINEAR */
    w.addr_u           = 1u; /* WRAP */
    w.addr_v           = 4u; /* BORDER */
    w.max_aniso        = 16u; /* exercises 4-bit clamp to 15 */
    assert(svc->warmup_pipeline(dev, &w) == P_D3D8_OK);

    p_d3d8_pipe_stats_t st1, st2;
    assert(svc->get_pipe_stats(dev, &st1) == P_D3D8_OK);
    assert(st1.pso_cached == 1u && st1.ds_cached == 1u && st1.smp_cached == 1u);

    /* Identical warmup must hit every cache (0 new PSO/DS/sampler allocations) */
    assert(svc->warmup_pipeline(dev, &w) == P_D3D8_OK);
    assert(svc->get_pipe_stats(dev, &st2) == P_D3D8_OK);
    assert(st2.pso_cached == 1u && st2.ds_cached == 1u && st2.smp_cached == 1u);

    /* VS_PROG + FFP with color_write_mask == 0 (MTLColorWriteMaskNone via 0x10u) */
    w.kind             = 1u;
    w.color_write_mask = 0u;
    assert(svc->warmup_pipeline(dev, &w) == P_D3D8_OK);

    /* FFP + PS_PROG on 4x MSAA R5G6B5 + D16 */
    w.kind             = 2u;
    w.color_fmt        = P_D3D8_FMT_R5G6B5;
    w.depth_fmt        = P_D3D8_FMT_D16;
    w.sample_count     = 4u;
    w.color_write_mask = 0xFu;
    assert(svc->warmup_pipeline(dev, &w) == P_D3D8_OK);

    /* VS_PROG + PS_PROG with BOTHSRCALPHA */
    w.kind         = 3u;
    w.color_fmt    = P_D3D8_FMT_X8R8G8B8;
    w.depth_fmt    = P_D3D8_FMT_D24S8;
    w.sample_count = 1u;
    w.src_blend    = 12u; /* BOTHSRCALPHA */
    assert(svc->warmup_pipeline(dev, &w) == P_D3D8_OK);

    /* PRESENT, BLIT & SMELTER_CLEAR utility PSOs */
    w.blend_enable = 0u;
    w.depth_fmt    = 0u;
    w.kind         = 4u; assert(svc->warmup_pipeline(dev, &w) == P_D3D8_OK);
    w.kind         = 8u; assert(svc->warmup_pipeline(dev, &w) == P_D3D8_OK);
    w.kind         = 9u; assert(svc->warmup_pipeline(dev, &w) == P_D3D8_OK);

    assert(svc->get_pipe_stats(dev, &st2) == P_D3D8_OK);
    assert(st2.pso_cached == 7u);
    printf("[PASS] T4_SPECIALIZED_PSOS_AND_DEDUP: %u PSOs (FFP/VS/PS/MSAA/Present/Blit/Clear), %u DS, %u SMP cached & deduped\n",
           st2.pso_cached, st2.ds_cached, st2.smp_cached);
}

int main(void) {
    bs_host_create_info_t hci;
    memset(&hci, 0, sizeof(hci));
    hci.size        = (uint32_t)sizeof(hci);
    hci.abi_version = BS_HOST_ABI_VERSION;
    hci.window_mode = BS_HOST_WINDOW_HEADLESS;
    bs_host_t *host = bs_host_create(&hci);
    assert(host != nullptr);

    uint32_t sid = 0u;
    assert(bs_host_load_plugin(host, "build/d3d8.patron", &sid) == BS_FORGE_OK);
    const p_d3d8_service_v1_t *svc =
        (const p_d3d8_service_v1_t *)bs_host_lookup_service(host, P_D3D8_SERVICE_NAME);
    assert(svc != nullptr && svc->abi_version == P_D3D8_ABI_V1);

    p_d3d8_present_params_t pp;
    memset(&pp, 0, sizeof(pp));
    pp.backbuffer_width  = 256u;
    pp.backbuffer_height = 256u;
    pp.backbuffer_format = P_D3D8_FMT_X8R8G8B8;
    pp.swap_effect       = P_D3D8_SWAPEFFECT_DISCARD;
    pp.windowed          = 1u;
    pp.enable_auto_ds    = 1u;
    pp.auto_ds_format    = P_D3D8_FMT_D24S8;
    p_d3d8_dev_t *dev    = svc->device_create(svc->ctx, &pp);
    assert(dev != nullptr);

    test_t1_aot_and_smelter(svc, dev);
    test_t2_vs_validation(svc, dev);
    test_t3_ps_validation(svc, dev);
    test_t4_specialized_psos_and_dedup(svc, dev);

    svc->device_destroy(dev);
    bs_host_destroy(host);
    printf("[ALL PASS] test_p_d3d8_pipe_gpu (Kind 2 Metal 4 GPU suite clean)\n");
    return 0;
}
