/*
 * d3d8.patron/src/p_d3d8_caps.cpp
 * Temper-backed DirectX 8.0 / 8.1 hardware caps, adapter identity, display-mode
 * enumeration, and table-driven format validation.
 */
#include "p_d3d8_caps.hpp"
#include "p_d3d8_formats.hpp"

#include "bs_bellows_mem_cpp.hpp"

#include <array>

namespace d3d8 {
namespace {

constexpr uint32_t kDefaultW = 1920u;
constexpr uint32_t kDefaultH = 1080u;
constexpr uint32_t kDefaultHz = 60u;

constexpr p_d3d8_wire_caps_rep_t kBaseCaps = {
    P_D3D8_OK, P_D3D8_DEVTYPE_HAL, 0u,
    0x00020000u, 0x301A0000u, 0x01DBBFF0u, 0x00000FF2u, 0x00776191u,
    0x000000FFu, 0x00001FFFu, 0x00001FFFu, 0x000000FFu, 0x00084208u,
    0x0001ECE5u, 0x07030700u, 0x03030300u, 0x03030300u, 0x0000003Fu,
    0x0000003Fu, 0x0000001Fu, 8192u, 8192u, 2048u, 8192u, 8192u, 16u,
    0x000000FFu, 0x00180008u, 0x03FFFFFFu, 8u, 8u, 0x0000007Bu, 8u,
    6u, 4u, 256u, 0x00FFFFFFu, 0x00FFFFFFu, 16u, 256u,
    P_D3D8_VS_1_1_TOKEN, 96u, P_D3D8_PS_1_4_TOKEN, 8.0f, 64.0f, 1.0e10f,
};

bool valid_dev_type(uint32_t dev_type) noexcept {
    return dev_type == P_D3D8_DEVTYPE_HAL || dev_type == P_D3D8_DEVTYPE_REF ||
           dev_type == P_D3D8_DEVTYPE_SW;
}

void copy_cstr(char *dst, size_t cap, const char *src, const char *fallback) noexcept {
    const char *text = (src && src[0] != '\0') ? src : fallback;
    size_t i = 0u;
    while (i + 1u < cap && text[i] != '\0') {
        dst[i] = text[i];
        ++i;
    }
    if (cap > 0u) dst[i] = '\0';
}

struct ModePair { uint32_t w, h; };
constexpr std::array<ModePair, 10> kStdRes = {{
    {640u, 480u}, {800u, 600u}, {1024u, 768u}, {1280u, 720u}, {1280u, 800u},
    {1280u, 1024u}, {1440u, 900u}, {1600u, 900u}, {1600u, 1200u}, {1920u, 1080u},
}};
constexpr std::array<uint32_t, 2> kModeFmts = {P_D3D8_FMT_X8R8G8B8, P_D3D8_FMT_R5G6B5};

uint32_t build_modes(const bs_display_metrics_t &m, p_d3d8_wire_mode_t *out,
                     uint32_t cap) noexcept {
    uint32_t n = 0u;
    bool has_native = false;
    for (const auto &r : kStdRes) {
        if (r.w > m.display_w || r.h > m.display_h) continue;
        if (r.w == m.display_w && r.h == m.display_h) has_native = true;
        for (uint32_t fmt : kModeFmts) {
            if (n < cap) out[n] = {r.w, r.h, m.refresh_hz, fmt};
            ++n;
        }
    }
    if (!has_native) {
        for (uint32_t fmt : kModeFmts) {
            if (n < cap) out[n] = {m.display_w, m.display_h, m.refresh_hz, fmt};
            ++n;
        }
    }
    return n;
}

} // namespace

CapsOracle::CapsOracle(const CapsDeps &deps) noexcept
    : temper_(deps.temper), win_svc_(deps.win_svc) {}

bs_display_metrics_t CapsOracle::query_metrics() const noexcept {
    bs_display_metrics_t m{};
    if (win_svc_ && win_svc_->get_display_metrics) {
        win_svc_->get_display_metrics(win_svc_->ctx, &m);
    }
    if (m.headless != 0u && m.display_w <= 640u && m.display_h <= 480u) {
        m.display_w = kDefaultW;
        m.display_h = kDefaultH;
    }
    if (m.display_w == 0u) m.display_w = kDefaultW;
    if (m.display_h == 0u) m.display_h = kDefaultH;
    if (m.refresh_hz == 0u) m.refresh_hz = kDefaultHz;
    if (m.window_w == 0u) m.window_w = m.display_w;
    if (m.window_h == 0u) m.window_h = m.display_h;
    return m;
}

uint32_t CapsOracle::max_tex_dim_2d() const noexcept {
    uint32_t d = (temper_ && temper_->max_tex_dim_2d > 0u) ? temper_->max_tex_dim_2d : 8192u;
    return (d > 16384u) ? 16384u : d;
}

uint32_t CapsOracle::max_tex_dim_3d() const noexcept {
    uint32_t d = (temper_ && temper_->max_tex_dim_3d > 0u) ? temper_->max_tex_dim_3d : 2048u;
    return (d > 2048u) ? 2048u : d;
}

int CapsOracle::get_caps(const p_d3d8_wire_caps_req_t &req,
                         p_d3d8_wire_caps_rep_t &out) const noexcept {
    if (req.adapter != 0u || !valid_dev_type(req.dev_type)) {
        bs_mem::zero_obj(out);
        out.status = P_D3D8_ERR_INVALID;
        return P_D3D8_ERR_INVALID;
    }
    const bool dx81 = (req.sdk_version >= P_D3D8_SDK_VER_81);
    bs_mem::copy_obj(out, kBaseCaps);
    out.dev_type = req.dev_type;
    out.caps2 = dx81 ? 0x301A0000u : 0x101A0000u;
    out.max_tex_w = max_tex_dim_2d();
    out.max_tex_h = max_tex_dim_2d();
    out.max_vol_ext = max_tex_dim_3d();
    out.ps_version = dx81 ? P_D3D8_PS_1_4_TOKEN : P_D3D8_PS_1_3_TOKEN;
    out.max_ps_value = dx81 ? 8.0f : 1.0f;
    return P_D3D8_OK;
}

int CapsOracle::get_adapter_id(uint32_t adapter,
                               p_d3d8_wire_adapter_id_rep_t &out) const noexcept {
    bs_mem::zero_obj(out);
    if (adapter != 0u) {
        out.status = P_D3D8_ERR_INVALID;
        return P_D3D8_ERR_INVALID;
    }
    const bs_temper_win_gpu_t *g = temper_ ? &temper_->win_gpu : nullptr;
    copy_cstr(out.driver, sizeof(out.driver), "d3d8.dll", "d3d8.dll");
    copy_cstr(out.description, sizeof(out.description),
              g ? g->gpu_name : nullptr, "Blacksmith Metal 4 D3D8");
    uint64_t hi = g ? static_cast<uint64_t>(g->win_driver_ver_hi) : 0x0006000Eu;
    uint64_t lo = g ? static_cast<uint64_t>(g->win_driver_ver_lo) : 0x000A0300u;
    out.driver_version = (hi << 32) | lo;
    out.vendor_id = (g && g->vendor_id) ? g->vendor_id : 0x10DEu;
    out.device_id = (g && g->device_id) ? g->device_id : 0x2F04u;
    out.subsys_id = (g && g->subsys_id) ? g->subsys_id : 0x2F0410DEu;
    out.revision = (g && g->revision) ? g->revision : 0xA1u;
    out.whql_level = 1u;
    out.dev_guid[0] = 0xD3u;
    out.dev_guid[1] = 0xD8u;
    out.dev_guid[2] = static_cast<uint8_t>(out.vendor_id & 0xFFu);
    out.dev_guid[3] = static_cast<uint8_t>(out.device_id & 0xFFu);
    out.status = P_D3D8_OK;
    return P_D3D8_OK;
}

uint32_t CapsOracle::mode_count(uint32_t adapter) const noexcept {
    if (adapter != 0u) return 0u;
    return build_modes(query_metrics(), nullptr, 0u);
}

int CapsOracle::enum_mode(const p_d3d8_wire_mode_req_t &req,
                          p_d3d8_wire_mode_rep_t &out) const noexcept {
    bs_mem::zero_obj(out);
    if (req.adapter != 0u) {
        out.status = P_D3D8_ERR_INVALID;
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_wire_mode_t modes[32];
    uint32_t count = build_modes(query_metrics(), modes, 32u);
    if (req.mode_idx >= count) {
        out.status = P_D3D8_ERR_INVALID;
        return P_D3D8_ERR_INVALID;
    }
    out.mode = modes[req.mode_idx];
    out.status = P_D3D8_OK;
    return P_D3D8_OK;
}

int CapsOracle::current_mode(uint32_t adapter, p_d3d8_wire_mode_rep_t &out) const noexcept {
    bs_mem::zero_obj(out);
    if (adapter != 0u) {
        out.status = P_D3D8_ERR_INVALID;
        return P_D3D8_ERR_INVALID;
    }
    bs_display_metrics_t m = query_metrics();
    out.mode = {m.display_w, m.display_h, m.refresh_hz, P_D3D8_FMT_X8R8G8B8};
    out.status = P_D3D8_OK;
    return P_D3D8_OK;
}

int CapsOracle::check_device_type(const p_d3d8_wire_check_req_t &req) const noexcept {
    if (req.adapter != 0u || !valid_dev_type(req.dev_type)) return P_D3D8_ERR_INVALID;
    const FormatDesc *disp = find_format(req.fmt_a);
    const FormatDesc *bb = find_format(req.fmt_b);
    if (!disp || (disp->flags & kFmtDisplay) == 0u) return P_D3D8_ERR_NOTAVAIL;
    if (!bb || (bb->flags & kFmtRt) == 0u) return P_D3D8_ERR_NOTAVAIL;
    if (req.windowed == 0u && req.fmt_a != req.fmt_b) {
        const bool ok_a8 = (req.fmt_a == P_D3D8_FMT_X8R8G8B8 && req.fmt_b == P_D3D8_FMT_A8R8G8B8);
        const bool ok_a1 = (req.fmt_a == P_D3D8_FMT_X1R5G5B5 && req.fmt_b == P_D3D8_FMT_A1R5G5B5);
        if (!ok_a8 && !ok_a1) return P_D3D8_ERR_NOTAVAIL;
    }
    return P_D3D8_OK;
}

int CapsOracle::check_device_format(const p_d3d8_wire_check_req_t &req) const noexcept {
    if (req.adapter != 0u || !valid_dev_type(req.dev_type)) return P_D3D8_ERR_INVALID;
    const FormatDesc *disp = find_format(req.fmt_a);
    if (!disp || (disp->flags & kFmtDisplay) == 0u) return P_D3D8_ERR_NOTAVAIL;
    if (req.rtype == P_D3D8_RTYPE_VBUFFER || req.rtype == P_D3D8_RTYPE_IBUFFER) {
        const bool is_buf_fmt = (req.fmt_b == P_D3D8_FMT_VERTEXDATA ||
                                 req.fmt_b == P_D3D8_FMT_INDEX16 ||
                                 req.fmt_b == P_D3D8_FMT_INDEX32);
        return is_buf_fmt ? P_D3D8_OK : P_D3D8_ERR_NOTAVAIL;
    }
    const FormatDesc *chk = find_format(req.fmt_b);
    if (!chk) return P_D3D8_ERR_NOTAVAIL;
    if ((req.usage & P_D3D8_USAGE_DEPTHSTENCIL) != 0u) {
        if ((req.usage & P_D3D8_USAGE_RENDERTARGET) != 0u) return P_D3D8_ERR_NOTAVAIL;
        return ((chk->flags & kFmtDepth) != 0u) ? P_D3D8_OK : P_D3D8_ERR_NOTAVAIL;
    }
    if ((req.usage & P_D3D8_USAGE_RENDERTARGET) != 0u) {
        return ((chk->flags & kFmtRt) != 0u) ? P_D3D8_OK : P_D3D8_ERR_NOTAVAIL;
    }
    return ((chk->flags & (kFmtTex | kFmtDepth)) != 0u) ? P_D3D8_OK : P_D3D8_ERR_NOTAVAIL;
}

int CapsOracle::check_depth_stencil_match(const p_d3d8_wire_check_req_t &req) const noexcept {
    if (req.adapter != 0u || !valid_dev_type(req.dev_type)) return P_D3D8_ERR_INVALID;
    const FormatDesc *disp = find_format(req.fmt_a);
    const FormatDesc *rt = find_format(req.fmt_b);
    const FormatDesc *ds = find_format(req.usage); /* usage carries ds_fmt */
    if (!disp || (disp->flags & kFmtDisplay) == 0u) return P_D3D8_ERR_NOTAVAIL;
    if (!rt || (rt->flags & kFmtRt) == 0u) return P_D3D8_ERR_NOTAVAIL;
    if (!ds || (ds->flags & kFmtDepth) == 0u) return P_D3D8_ERR_NOTAVAIL;
    return P_D3D8_OK;
}

int CapsOracle::check_multisample(const p_d3d8_wire_check_req_t &req) const noexcept {
    if (req.adapter != 0u || !valid_dev_type(req.dev_type)) return P_D3D8_ERR_INVALID;
    const FormatDesc *surf = find_format(req.fmt_a);
    if (!surf || (surf->flags & (kFmtRt | kFmtDepth)) == 0u) return P_D3D8_ERR_NOTAVAIL;
    if (req.msaa == 0u || req.msaa == 2u || req.msaa == 4u) return P_D3D8_OK;
    return P_D3D8_ERR_NOTAVAIL;
}

} // namespace d3d8
