/*
 * d3d8.patron/tests/test_p_d3d8_core_gpu.c
 * Kind #1 Real Metal 4 GPU Verification Suite for d3d8.patron.
 *
 * Loads the packed & codesigned build/d3d8.patron MH_BUNDLE dynamically via
 * Shopkeep (bs_host_load_plugin) — ZERO Blacksmith internal headers, ZERO mocks.
 * Run under MTL_DEBUG_LAYER=1 BS_CORE_STRICT=1 after `make audit` passes.
 */
#include "bs_shopkeep_host.h"
#include "p_d3d8_contract.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int abs_i(int v) { return v < 0 ? -v : v; }

static void test_t1_caps_and_modes(bs_host_t *host, const p_d3d8_service_v1_t *svc) {
    const bs_temper_profile_t *tp = bs_host_get_temper_profile(host);
    assert(tp != nullptr);

    p_d3d8_caps_t caps;
    memset(&caps, 0, sizeof(caps));
    assert(svc->get_caps(svc->ctx, &caps) == P_D3D8_OK);
    assert(caps.device_type == P_D3D8_DEVTYPE_HAL);
    assert(caps.max_texture_width == tp->max_tex_dim_2d);
    assert(caps.max_texture_height == tp->max_tex_dim_2d);
    assert(caps.max_volume_extent == tp->max_tex_dim_3d);
    assert(caps.vertex_shader_version == 0xFFFE0101u);
    assert(caps.pixel_shader_version == 0xFFFF0104u);
    assert(caps.max_vertex_shader_const == 96u);
    assert(caps.max_texture_blend_stages == 8u);
    assert(caps.max_simultaneous_textures == caps.max_texture_blend_stages);
    assert(caps.max_simultaneous_textures <= tp->max_arg_tex_binds);
    assert(caps.max_simultaneous_textures <= tp->max_arg_smp_binds);
    assert(caps.max_streams == 8u);
    assert(caps.max_streams <= tp->max_vtx_buf_layouts);
    assert((caps.supported_sample_mask & (1u << 4)) != 0u);

    p_d3d8_display_mode_t cur_dm;
    memset(&cur_dm, 0, sizeof(cur_dm));
    assert(svc->get_display_mode(svc->ctx, &cur_dm) == P_D3D8_OK);
    const bs_display_metrics_t *hm = bs_host_get_display_metrics(host);
    assert(hm != nullptr);
    assert(cur_dm.width == hm->display_w && cur_dm.height == hm->display_h);
    assert(cur_dm.refresh_rate > 0u && cur_dm.format == P_D3D8_FMT_X8R8G8B8);

    p_d3d8_adapter_id_t aid;
    memset(&aid, 0, sizeof(aid));
    assert(svc->get_adapter_id(svc->ctx, &aid) == P_D3D8_OK);
    assert(strcmp(aid.driver, "d3d8.dll") == 0);
    assert(aid.description[0] != '\0');
    assert(aid.vendor_id == 0x106Bu);
    assert(aid.video_mem_bytes > 0ull);

    uint32_t total_modes = svc->enum_modes(svc->ctx, nullptr, 0u);
    assert(total_modes >= 2u && (total_modes % 2u) == 0u);
    p_d3d8_display_mode_t modes[64];
    uint32_t got = svc->enum_modes(svc->ctx, modes, 64u);
    assert(got == total_modes);
    assert(modes[0].format == P_D3D8_FMT_X8R8G8B8);
    assert(modes[total_modes / 2u].format == P_D3D8_FMT_R5G6B5);

    assert(svc->check_device_type(svc->ctx, P_D3D8_FMT_X8R8G8B8, P_D3D8_FMT_A8R8G8B8, 1u) == P_D3D8_OK);
    assert(svc->check_device_type(svc->ctx, P_D3D8_FMT_R5G6B5, P_D3D8_FMT_R5G6B5, 0u) == P_D3D8_OK);
    assert(svc->check_device_type(svc->ctx, P_D3D8_FMT_R5G6B5, P_D3D8_FMT_R5G6B5, 1u) != P_D3D8_OK);
    assert(svc->check_device_format(svc->ctx, P_D3D8_FMT_X8R8G8B8, 0u, P_D3D8_RTYPE_TEXTURE, P_D3D8_FMT_DXT1) == P_D3D8_OK);
    assert(svc->check_device_format(svc->ctx, P_D3D8_FMT_X8R8G8B8, 0u, P_D3D8_RTYPE_VOLUMETEXTURE, P_D3D8_FMT_DXT1) != P_D3D8_OK);
    assert(svc->check_device_format(svc->ctx, P_D3D8_FMT_X8R8G8B8, P_D3D8_USAGE_RENDERTARGET, P_D3D8_RTYPE_SURFACE, P_D3D8_FMT_A4R4G4B4) != P_D3D8_OK);
    assert(svc->check_device_format(svc->ctx, P_D3D8_FMT_X8R8G8B8, P_D3D8_USAGE_DEPTHSTENCIL, P_D3D8_RTYPE_SURFACE, P_D3D8_FMT_D24S8) == P_D3D8_OK);
    assert(svc->check_device_format(svc->ctx, P_D3D8_FMT_X8R8G8B8, P_D3D8_USAGE_DEPTHSTENCIL, P_D3D8_RTYPE_TEXTURE, P_D3D8_FMT_D24S8) != P_D3D8_OK);
    assert(svc->check_depth_stencil(svc->ctx, P_D3D8_FMT_X8R8G8B8, P_D3D8_FMT_A8R8G8B8, P_D3D8_FMT_D24S8) == P_D3D8_OK);
    assert(svc->check_multisample(svc->ctx, P_D3D8_FMT_A8R8G8B8, 4u) == P_D3D8_OK);
    assert(svc->check_multisample(svc->ctx, P_D3D8_FMT_DXT1, 4u) != P_D3D8_OK);
    assert(svc->check_multisample(svc->ctx, P_D3D8_FMT_A8R8G8B8, 8u) != P_D3D8_OK);

    printf("[PASS] T1_CAPS_AND_MODES: chip='%s' max2d=%u max3d=%u modes=%u alpha0_errata=%u\n",
           aid.description, caps.max_texture_width, caps.max_volume_extent,
           total_modes, caps.alpha0_border_errata);
}

static void test_t2_msaa_devices(const p_d3d8_service_v1_t *svc) {
    p_d3d8_present_params_t pp;
    memset(&pp, 0, sizeof(pp));
    pp.backbuffer_width  = 128u;
    pp.backbuffer_height = 128u;
    pp.backbuffer_format = P_D3D8_FMT_A8R8G8B8;
    pp.multisample_type  = 4u;
    pp.swap_effect       = P_D3D8_SWAPEFFECT_COPY; /* invalid with MSAA */
    pp.windowed          = 1u;
    assert(svc->device_create(svc->ctx, &pp) == nullptr);

    pp.swap_effect    = P_D3D8_SWAPEFFECT_DISCARD;
    pp.enable_auto_ds = 1u;
    pp.auto_ds_format = P_D3D8_FMT_D24S8;
    p_d3d8_dev_t *dev4 = svc->device_create(svc->ctx, &pp);
    assert(dev4 != nullptr);
    assert(svc->device_get_backbuffer(dev4) != 0u);
    assert(svc->device_get_depth_stencil(dev4) != 0u);
    svc->device_destroy(dev4);

    pp.multisample_type = 2u;
    p_d3d8_dev_t *dev2 = svc->device_create(svc->ctx, &pp);
    assert(dev2 != nullptr);
    svc->device_destroy(dev2);
    printf("[PASS] T2_MSAA_DEVICES: 4x & 2x MSAA RT+D24S8 created and retired cleanly\n");
}

static void test_t3_buffers(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    p_d3d8_buf_desc_t bd;
    memset(&bd, 0, sizeof(bd));
    bd.byte_size = 0u;
    assert(svc->buf_create(dev, &bd) == 0u);

    bd.byte_size = 4096u;
    bd.usage     = P_D3D8_USAGE_DYNAMIC | P_D3D8_USAGE_WRITEONLY;
    bd.format    = P_D3D8_FMT_VERTEXDATA;
    bd.pool      = P_D3D8_POOL_DEFAULT;
    uint32_t vb  = svc->buf_create(dev, &bd);
    assert(vb != 0u);

    void *ptr = nullptr;
    assert(svc->buf_lock(dev, vb, 0u, 0u, 0u, &ptr) == P_D3D8_OK && ptr != nullptr);
    uint8_t expect[4096];
    for (uint32_t i = 0u; i < 4096u; i++) expect[i] = (uint8_t)((i * 37u + 11u) & 0xFFu);
    memcpy(ptr, expect, 4096u);
    assert(svc->buf_unlock(dev, vb) == P_D3D8_OK);

    uint8_t got[4096];
    memset(got, 0, sizeof(got));
    assert(svc->buf_readback(dev, vb, 0u, got, 4096u) == P_D3D8_OK);
    assert(memcmp(got, expect, 4096u) == 0);

    /* Partial sub-range update */
    assert(svc->buf_lock(dev, vb, 256u, 128u, 0u, &ptr) == P_D3D8_OK);
    memset(ptr, 0xA5, 128u);
    memset(expect + 256u, 0xA5, 128u);
    assert(svc->buf_unlock(dev, vb) == P_D3D8_OK);
    assert(svc->buf_readback(dev, vb, 0u, got, 4096u) == P_D3D8_OK);
    assert(memcmp(got, expect, 4096u) == 0);

    /* READONLY lock does not upload mutations */
    assert(svc->buf_lock(dev, vb, 0u, 64u, P_D3D8_LOCK_READONLY, &ptr) == P_D3D8_OK);
    ((uint8_t *)ptr)[0] ^= 0xFFu;
    assert(svc->buf_unlock(dev, vb) == P_D3D8_OK);
    assert(svc->buf_readback(dev, vb, 0u, got, 64u) == P_D3D8_OK);
    assert(got[0] == expect[0]);

    /* DISCARD rename allocates fresh GPU buffer and retires old */
    assert(svc->buf_lock(dev, vb, 0u, 4096u, P_D3D8_LOCK_DISCARD, &ptr) == P_D3D8_OK);
    for (uint32_t i = 0u; i < 4096u; i++) expect[i] = (uint8_t)((i * 13u + 99u) & 0xFFu);
    memcpy(ptr, expect, 4096u);
    assert(svc->buf_unlock(dev, vb) == P_D3D8_OK);
    assert(svc->buf_readback(dev, vb, 0u, got, 4096u) == P_D3D8_OK);
    assert(memcmp(got, expect, 4096u) == 0);

    /* OOB rejected */
    assert(svc->buf_lock(dev, vb, 4000u, 256u, 0u, &ptr) != P_D3D8_OK);

    svc->buf_destroy(dev, vb);
    printf("[PASS] T3_BUFFERS: full/partial/readonly/DISCARD-rename GPU readback exact\n");
}

static void check_fmt_roundtrip(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev,
                                uint32_t fmt, uint32_t w, uint32_t h,
                                const uint8_t *src, uint32_t bytes, int mode) {
    p_d3d8_tex_desc_t td;
    memset(&td, 0, sizeof(td));
    td.rtype        = P_D3D8_RTYPE_TEXTURE;
    td.width        = w;
    td.height       = h;
    td.depth        = 1u;
    td.mip_levels   = 1u;
    td.format       = fmt;
    td.pool         = P_D3D8_POOL_MANAGED;
    td.sample_count = 1u;
    uint32_t th     = svc->tex_create(dev, &td);
    assert(th != 0u);
    assert(svc->tex_upload(dev, th, 0u, 0u, nullptr, src, 0u, 0u) == P_D3D8_OK);

    uint8_t *dst = (uint8_t *)calloc(1u, bytes);
    assert(dst != nullptr);
    assert(svc->tex_readback(dev, th, 0u, 0u, nullptr, dst, 0u, 0u) == P_D3D8_OK);

    if (mode == 0) { /* bit-exact */
        assert(memcmp(src, dst, bytes) == 0);
    } else if (mode == 1) { /* X4R4G4B4: top nibble always 0xF */
        for (uint32_t i = 0u; i < bytes; i += 2u) {
            uint16_t a = (uint16_t)(src[i] | ((uint16_t)src[i + 1u] << 8));
            uint16_t b = (uint16_t)(dst[i] | ((uint16_t)dst[i + 1u] << 8));
            assert((a & 0x0FFFu) == (b & 0x0FFFu));
            assert((b & 0xF000u) == 0xF000u);
        }
    } else if (mode == 2) { /* X8L8V8U8: low 3 bytes exact, X byte 0 */
        for (uint32_t i = 0u; i < bytes; i += 4u) {
            assert(dst[i + 0u] == src[i + 0u]);
            assert(dst[i + 1u] == src[i + 1u]);
            assert(dst[i + 2u] == src[i + 2u]);
            assert(dst[i + 3u] == 0u);
        }
    } else if (mode == 3) { /* YUY2/UYVY: BT.601 studio range tolerance */
        for (uint32_t i = 0u; i < bytes; i++) {
            assert(abs_i((int)dst[i] - (int)src[i]) <= 3);
        }
    }
    free(dst);
    svc->tex_destroy(dev, th);
}

static void test_t4_all_37_formats(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    /* All 10 CPU-converted formats tested end-to-end on Metal 4 GPU */
    uint8_t buf[64];
    for (uint32_t i = 0u; i < sizeof(buf); i++) buf[i] = (uint8_t)((i * 29u + 7u) & 0xFFu);

    check_fmt_roundtrip(svc, dev, P_D3D8_FMT_A4R4G4B4, 4u, 4u, buf, 32u, 0);
    check_fmt_roundtrip(svc, dev, P_D3D8_FMT_X4R4G4B4, 4u, 4u, buf, 32u, 1);

    uint8_t x8l8[64];
    for (uint32_t i = 0u; i < 16u; i++) {
        x8l8[i * 4u + 0u] = (uint8_t)(int8_t)((int)i * 15 - 120); /* avoid -128 clamp */
        x8l8[i * 4u + 1u] = (uint8_t)(int8_t)(120 - (int)i * 14);
        x8l8[i * 4u + 2u] = (uint8_t)(i * 17u);
        x8l8[i * 4u + 3u] = 0xCCu;
    }
    check_fmt_roundtrip(svc, dev, P_D3D8_FMT_X8L8V8U8, 4u, 4u, x8l8, 64u, 2);
    check_fmt_roundtrip(svc, dev, P_D3D8_FMT_R8G8B8,   4u, 4u, buf, 48u, 0);
    check_fmt_roundtrip(svc, dev, P_D3D8_FMT_R3G3B2,   4u, 4u, buf, 16u, 0);
    check_fmt_roundtrip(svc, dev, P_D3D8_FMT_A8R3G3B2, 4u, 4u, buf, 32u, 0);
    check_fmt_roundtrip(svc, dev, P_D3D8_FMT_A4L4,     4u, 4u, buf, 16u, 0);

    uint8_t l6v5[32];
    for (uint32_t i = 0u; i < 16u; i++) {
        uint32_t u = (i % 15u);         /* 0..14 (avoids -16 clamp) */
        uint32_t v = ((i + 5u) % 15u);
        uint32_t l = (i * 4u) & 0x3Fu;
        uint16_t p = (uint16_t)(u | (v << 5) | (l << 10));
        l6v5[i * 2u + 0u] = (uint8_t)(p & 0xFFu);
        l6v5[i * 2u + 1u] = (uint8_t)(p >> 8);
    }
    check_fmt_roundtrip(svc, dev, P_D3D8_FMT_L6V5U5, 4u, 4u, l6v5, 32u, 0);

    uint8_t yuv[32];
    for (uint32_t i = 0u; i < 8u; i++) { /* neutral studio YUV pairs */
        yuv[i * 4u + 0u] = (uint8_t)(80u + i * 16u);
        yuv[i * 4u + 1u] = 128u;
        yuv[i * 4u + 2u] = (uint8_t)(90u + i * 14u);
        yuv[i * 4u + 3u] = 128u;
    }
    check_fmt_roundtrip(svc, dev, P_D3D8_FMT_YUY2, 4u, 4u, yuv, 32u, 3);
    for (uint32_t i = 0u; i < 8u; i++) {
        yuv[i * 4u + 0u] = 128u;
        yuv[i * 4u + 1u] = (uint8_t)(80u + i * 16u);
        yuv[i * 4u + 2u] = 128u;
        yuv[i * 4u + 3u] = (uint8_t)(90u + i * 14u);
    }
    check_fmt_roundtrip(svc, dev, P_D3D8_FMT_UYVY, 4u, 4u, yuv, 32u, 3);

    /* Remaining 20 color/BC formats bit-exact GPU upload + readback */
    static const struct { uint32_t fmt; uint32_t bytes; } kNativeColor[20] = {
        { P_D3D8_FMT_A8R8G8B8,    64u }, { P_D3D8_FMT_X8R8G8B8,    64u },
        { P_D3D8_FMT_R5G6B5,      32u }, { P_D3D8_FMT_A1R5G5B5,    32u },
        { P_D3D8_FMT_X1R5G5B5,    32u }, { P_D3D8_FMT_A8,          16u },
        { P_D3D8_FMT_L8,          16u }, { P_D3D8_FMT_A8L8,        32u },
        { P_D3D8_FMT_P8,          16u }, { P_D3D8_FMT_A8P8,        32u },
        { P_D3D8_FMT_V8U8,        32u }, { P_D3D8_FMT_Q8W8V8U8,    64u },
        { P_D3D8_FMT_V16U16,      64u }, { P_D3D8_FMT_A2B10G10R10, 64u },
        { P_D3D8_FMT_G16R16,      64u }, { P_D3D8_FMT_DXT1,         8u },
        { P_D3D8_FMT_DXT2,        16u }, { P_D3D8_FMT_DXT3,        16u },
        { P_D3D8_FMT_DXT4,        16u }, { P_D3D8_FMT_DXT5,        16u },
    };
    for (size_t i = 0u; i < 20u; i++) {
        check_fmt_roundtrip(svc, dev, kNativeColor[i].fmt, 4u, 4u, buf, kNativeColor[i].bytes, 0);
    }

    /* All 7 Depth/Stencil formats created on Metal 4 GPU */
    static const uint32_t kDsFmts[7] = {
        P_D3D8_FMT_D16, P_D3D8_FMT_D16_LOCKABLE, P_D3D8_FMT_D32, P_D3D8_FMT_D24X8,
        P_D3D8_FMT_D24S8, P_D3D8_FMT_D24X4S4, P_D3D8_FMT_D15S1,
    };
    for (size_t i = 0u; i < 7u; i++) {
        p_d3d8_tex_desc_t dsd;
        memset(&dsd, 0, sizeof(dsd));
        dsd.rtype        = P_D3D8_RTYPE_SURFACE;
        dsd.width        = 16u;
        dsd.height       = 16u;
        dsd.depth        = 1u;
        dsd.mip_levels   = 1u;
        dsd.format       = kDsFmts[i];
        dsd.usage        = P_D3D8_USAGE_DEPTHSTENCIL;
        dsd.sample_count = 1u;
        uint32_t dh      = svc->tex_create(dev, &dsd);
        assert(dh != 0u);
        svc->tex_destroy(dev, dh);
    }
    printf("[PASS] T4_ALL_37_FORMATS: 10 CPU codecs + 20 native/swizzled/BC + 7 DS verified on GPU\n");
}

static void test_t5_2d_cube_3d_transfers(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    /* 2D mipmap + sub-rect upload + T2T copy */
    p_d3d8_tex_desc_t td;
    memset(&td, 0, sizeof(td));
    td.rtype        = P_D3D8_RTYPE_TEXTURE;
    td.width        = 16u;
    td.height       = 16u;
    td.depth        = 1u;
    td.mip_levels   = 0u; /* full chain: 16, 8, 4, 2, 1 */
    td.format       = P_D3D8_FMT_A8R8G8B8;
    td.sample_count = 1u;
    uint32_t t_src  = svc->tex_create(dev, &td);
    uint32_t t_dst  = svc->tex_create(dev, &td);
    assert(t_src != 0u && t_dst != 0u);

    uint32_t sub[4 * 4];
    for (uint32_t i = 0u; i < 16u; i++) sub[i] = 0xFF102000u | (i * 0x11u);
    p_d3d8_box_t box = { 4u, 4u, 8u, 8u, 0u, 1u };
    assert(svc->tex_upload(dev, t_src, 0u, 0u, &box, sub, 16u, 0u) == P_D3D8_OK);
    assert(svc->tex_copy(dev, t_src, 0u, 0u, &box, t_dst, 0u, 0u, 8u, 8u, 0u) == P_D3D8_OK);
    uint32_t rb2d[4 * 4];
    p_d3d8_box_t dbox = { 8u, 8u, 12u, 12u, 0u, 1u };
    assert(svc->tex_readback(dev, t_dst, 0u, 0u, &dbox, rb2d, 16u, 0u) == P_D3D8_OK);
    assert(memcmp(sub, rb2d, sizeof(sub)) == 0);

    /* Mip 2 (4x4) upload + readback */
    assert(svc->tex_upload(dev, t_src, 2u, 0u, nullptr, sub, 16u, 0u) == P_D3D8_OK);
    memset(rb2d, 0, sizeof(rb2d));
    assert(svc->tex_readback(dev, t_src, 2u, 0u, nullptr, rb2d, 16u, 0u) == P_D3D8_OK);
    assert(memcmp(sub, rb2d, sizeof(sub)) == 0);
    svc->tex_destroy(dev, t_src);
    svc->tex_destroy(dev, t_dst);

    /* Cubemap 6 faces (swizzled X8R8G8B8 view!) */
    td.rtype      = P_D3D8_RTYPE_CUBETEXTURE;
    td.width      = 8u;
    td.height     = 8u;
    td.mip_levels = 2u;
    td.format     = P_D3D8_FMT_X8R8G8B8;
    uint32_t cube = svc->tex_create(dev, &td);
    assert(cube != 0u);
    uint32_t face_px[8 * 8];
    for (uint32_t f = 0u; f < 6u; f++) {
        for (uint32_t i = 0u; i < 64u; i++) face_px[i] = 0xFF000000u | (f << 16) | i;
        assert(svc->tex_upload(dev, cube, 0u, f, nullptr, face_px, 32u, 0u) == P_D3D8_OK);
    }
    for (uint32_t f = 0u; f < 6u; f++) {
        uint32_t got[8 * 8];
        assert(svc->tex_readback(dev, cube, 0u, f, nullptr, got, 32u, 0u) == P_D3D8_OK);
        for (uint32_t i = 0u; i < 64u; i++) {
            assert(got[i] == (0xFF000000u | (f << 16) | i));
        }
    }
    svc->tex_destroy(dev, cube);

    /* 3D Volume texture (8x8x4) multi-slice upload, copy & readback */
    td.rtype      = P_D3D8_RTYPE_VOLUMETEXTURE;
    td.width      = 8u;
    td.height     = 8u;
    td.depth      = 4u;
    td.mip_levels = 1u;
    td.format     = P_D3D8_FMT_A8R8G8B8;
    uint32_t vsrc = svc->tex_create(dev, &td);
    uint32_t vdst = svc->tex_create(dev, &td);
    assert(vsrc != 0u && vdst != 0u);
    uint32_t vol[4 * 8 * 8];
    for (uint32_t z = 0u; z < 4u; z++) {
        for (uint32_t i = 0u; i < 64u; i++) vol[z * 64u + i] = 0xAA000000u | (z << 16) | (i * 3u);
    }
    p_d3d8_box_t vbox = { 0u, 0u, 8u, 8u, 0u, 4u };
    assert(svc->tex_upload(dev, vsrc, 0u, 0u, &vbox, vol, 32u, 256u) == P_D3D8_OK);
    p_d3d8_box_t cbox = { 0u, 0u, 8u, 8u, 1u, 3u };
    assert(svc->tex_copy(dev, vsrc, 0u, 0u, &cbox, vdst, 0u, 0u, 0u, 0u, 0u) == P_D3D8_OK);
    uint32_t vgot[2 * 8 * 8];
    p_d3d8_box_t rbox = { 0u, 0u, 8u, 8u, 0u, 2u };
    assert(svc->tex_readback(dev, vdst, 0u, 0u, &rbox, vgot, 32u, 256u) == P_D3D8_OK);
    assert(memcmp(vgot, vol + 64u, sizeof(vgot)) == 0);
    svc->tex_destroy(dev, vsrc);
    svc->tex_destroy(dev, vdst);
    printf("[PASS] T5_2D_CUBE_3D_TRANSFERS: 2D mips/subrect + 6-face Cube + 3D Volume exact\n");
}

static void test_t6_palettes(const p_d3d8_service_v1_t *svc, p_d3d8_dev_t *dev) {
    p_d3d8_pal_entry_t got[P_D3D8_PALETTE_ENTRIES];
    assert(svc->palette_get(dev, 0u, got) == P_D3D8_OK);
    assert(got[0].r == 255u && got[255].flags == 255u);
    assert(svc->palette_get(dev, 65535u, got) == P_D3D8_OK);
    assert(got[128].g == 255u);

    p_d3d8_pal_entry_t pal[P_D3D8_PALETTE_ENTRIES];
    for (uint32_t i = 0u; i < P_D3D8_PALETTE_ENTRIES; i++) {
        pal[i].r     = (uint8_t)i;
        pal[i].g     = (uint8_t)(255u - i);
        pal[i].b     = (uint8_t)((i * 7u) & 0xFFu);
        pal[i].flags = (uint8_t)(i ^ 0x5Au);
    }
    assert(svc->palette_set(dev, 65535u, pal) == P_D3D8_OK);
    assert(svc->palette_get(dev, 65535u, got) == P_D3D8_OK);
    assert(memcmp(pal, got, sizeof(pal)) == 0);
    assert(svc->palette_set_current(dev, 65535u) == P_D3D8_OK);
    assert(svc->palette_get_current(dev) == 65535u);
    assert(svc->palette_set_current(dev, 65536u) != P_D3D8_OK);
    printf("[PASS] T6_PALETTES: 65,536-slot sparse PaletteSet round-trip & bounds OK\n");
}

static void test_t7_forge_events_and_transfers(bs_host_t *host, const p_d3d8_service_v1_t *svc,
                                               p_d3d8_dev_t *dev) {
    bs_forge_t *forge = bs_host_get_forge(host);
    assert(forge != nullptr);

    /* Forge on_event dispatch: window resize/focus, capture hotkey, GPU fault */
    bs_window_event_t we;
    memset(&we, 0, sizeof(we));
    we.event_type = BS_WINDOW_EVENT_RESIZE;
    we.w          = 1600u;
    we.h          = 900u;
    assert(bs_forge_dispatch_event(forge, BS_FORGE_EVENT_WINDOW, &we, (uint32_t)sizeof(we)) == BS_FORGE_OK);

    we.event_type = BS_WINDOW_EVENT_FOCUS;
    we.flags      = 1u;
    assert(bs_forge_dispatch_event(forge, BS_FORGE_EVENT_WINDOW, &we, (uint32_t)sizeof(we)) == BS_FORGE_OK);

    uint32_t hk = BS_WINDOW_HOTKEY_FRAME_CAPTURE;
    assert(bs_forge_dispatch_event(forge, BS_FORGE_EVENT_HOTKEY, &hk, (uint32_t)sizeof(hk)) == BS_FORGE_OK);

    uint32_t fault_code = 0x42u;
    assert(bs_forge_dispatch_event(forge, BS_FORGE_EVENT_GPU_FAULT, &fault_code,
                                   (uint32_t)sizeof(fault_code)) == BS_FORGE_OK);

    /* Full-mip 2D upload_texture -> Anvil copy_tex (source preserved) -> 1x1 & full readback_texture */
    p_d3d8_tex_desc_t td;
    memset(&td, 0, sizeof(td));
    td.rtype        = P_D3D8_RTYPE_TEXTURE;
    td.width        = 16u;
    td.height       = 16u;
    td.depth        = 1u;
    td.mip_levels   = 1u;
    td.format       = P_D3D8_FMT_A8R8G8B8;
    td.sample_count = 1u;
    uint32_t src_t  = svc->tex_create(dev, &td);
    uint32_t dst_t  = svc->tex_create(dev, &td);
    assert(src_t != 0u && dst_t != 0u);

    uint32_t src_px[16 * 16];
    for (uint32_t i = 0u; i < 256u; i++) src_px[i] = 0xFF000000u | ((i * 7u) << 8) | i;
    assert(svc->tex_upload(dev, src_t, 0u, 0u, nullptr, src_px, 16u * 4u, 0u) == P_D3D8_OK);
    assert(svc->tex_copy(dev, src_t, 0u, 0u, nullptr, dst_t, 0u, 0u, 0u, 0u, 0u) == P_D3D8_OK);

    uint32_t dst_px[16 * 16];
    memset(dst_px, 0, sizeof(dst_px));
    assert(svc->tex_readback(dev, dst_t, 0u, 0u, nullptr, dst_px, 16u * 4u, 0u) == P_D3D8_OK);
    assert(memcmp(src_px, dst_px, sizeof(src_px)) == 0);

    /* Verify source texture remained intact (src_used_later=1) + 1x1 (0,0) readback_texture */
    p_d3d8_box_t one = { 0u, 0u, 1u, 1u, 0u, 1u };
    uint32_t px0     = 0u;
    assert(svc->tex_readback(dev, src_t, 0u, 0u, &one, &px0, 4u, 0u) == P_D3D8_OK);
    assert(px0 == src_px[0]);
    svc->tex_destroy(dev, src_t);
    svc->tex_destroy(dev, dst_t);

    /* Anvil slot recycling churn + zero-dim default device creation via host display metrics */
    for (uint32_t i = 0u; i < 128u; i++) {
        uint32_t h = svc->tex_create(dev, &td);
        assert(h != 0u);
        if (i == 0u || i == 127u) {
            assert(svc->tex_upload(dev, h, 0u, 0u, nullptr, src_px, 16u * 4u, 0u) == P_D3D8_OK);
            uint32_t chk = 0u;
            assert(svc->tex_readback(dev, h, 0u, 0u, &one, &chk, 4u, 0u) == P_D3D8_OK);
            assert(chk == src_px[0]);
        }
        svc->tex_destroy(dev, h);
    }

    p_d3d8_present_params_t zpp;
    memset(&zpp, 0, sizeof(zpp));
    zpp.swap_effect = P_D3D8_SWAPEFFECT_DISCARD;
    zpp.windowed    = 1u;
    p_d3d8_dev_t *zdev = svc->device_create(svc->ctx, &zpp);
    assert(zdev != nullptr && svc->device_get_backbuffer(zdev) != 0u);
    svc->device_destroy(zdev);

    printf("[PASS] T7_FORGE_EVENTS_AND_TRANSFERS: on_event + upload/copy_tex/readback + 128x slot recycle OK\n");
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
    int rc = bs_host_load_plugin(host, "build/d3d8.patron", &sid);
    if (rc != BS_FORGE_OK) {
        fprintf(stderr, "[FAIL] bs_host_load_plugin(build/d3d8.patron) rc=%d\n", rc);
        bs_host_destroy(host);
        return 1;
    }

    bs_cap_info_v1_t cap;
    memset(&cap, 0, sizeof(cap));
    assert(bs_host_resolve_capability(host, BS_CAP_DOMAIN_DRIVER, P_D3D8_CAP_DRIVER, &cap) == BS_FORGE_OK);
    const p_d3d8_service_v1_t *svc =
        (const p_d3d8_service_v1_t *)bs_host_lookup_service(host, P_D3D8_SERVICE_NAME);
    assert(svc != nullptr && svc == (const p_d3d8_service_v1_t *)cap.service_ptr);
    assert(svc->abi_version == P_D3D8_ABI_V1 && svc->ctx != nullptr);
    printf("[PASS] T0_PATRON_BOOT: loaded build/d3d8.patron (sid=%u cap='%s' provider='%s')\n",
           sid, cap.cap_name, cap.provider_name);

    test_t1_caps_and_modes(host, svc);
    test_t2_msaa_devices(svc);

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

    test_t3_buffers(svc, dev);
    test_t4_all_37_formats(svc, dev);
    test_t5_2d_cube_3d_transfers(svc, dev);
    test_t6_palettes(svc, dev);
    test_t7_forge_events_and_transfers(host, svc, dev);

    svc->device_destroy(dev);
    bs_host_destroy(host);
    printf("[ALL PASS] test_p_d3d8_core_gpu (Kind 1 Metal 4 GPU suite clean)\n");
    return 0;
}
