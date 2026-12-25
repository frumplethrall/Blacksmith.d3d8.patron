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

} // namespace

CapsOracle::CapsOracle(const CapsDeps &deps) noexcept
    : temper_(deps.temper), win_svc_(deps.win_svc) {}

bs_display_metrics_t CapsOracle::query_metrics() const noexcept {
    bs_display_metrics_t m{};
    if (win_svc_ && win_svc_->get_display_metrics) {
        win_svc_->get_display_metrics(win_svc_->ctx, &m);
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

} // namespace d3d8
