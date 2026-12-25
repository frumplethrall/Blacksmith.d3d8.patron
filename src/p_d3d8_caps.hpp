/*
 * d3d8.patron/src/p_d3d8_caps.hpp
 * Temper-backed DirectX 8.0 / 8.1 hardware caps, adapter identity, display-mode
 * enumeration, and single-table format validation oracle.
 */
#ifndef P_D3D8_CAPS_HPP
#define P_D3D8_CAPS_HPP

#include "bs_abi_display_metrics.h"
#include "bs_abi_temper.h"
#include "bs_forge_window_contract.h"
#include "p_d3d8_raii.hpp"
#include "p_d3d8_wire.h"

#include <cstdint>

namespace d3d8 {

struct CapsDeps {
    const bs_temper_profile_t          *temper;
    const bs_forge_window_service_v1_t *win_svc;
};

class CapsOracle final : NonCopyable {
public:
    explicit CapsOracle(const CapsDeps &deps) noexcept;

    int get_caps(const p_d3d8_wire_caps_req_t &req,
                 p_d3d8_wire_caps_rep_t &out) const noexcept;
    int get_adapter_id(uint32_t adapter,
                       p_d3d8_wire_adapter_id_rep_t &out) const noexcept;
    uint32_t mode_count(uint32_t adapter) const noexcept;
    int enum_mode(const p_d3d8_wire_mode_req_t &req,
                  p_d3d8_wire_mode_rep_t &out) const noexcept;
    int current_mode(uint32_t adapter, p_d3d8_wire_mode_rep_t &out) const noexcept;

    int check_device_type(const p_d3d8_wire_check_req_t &req) const noexcept;
    int check_device_format(const p_d3d8_wire_check_req_t &req) const noexcept;
    int check_depth_stencil_match(const p_d3d8_wire_check_req_t &req) const noexcept;
    int check_multisample(const p_d3d8_wire_check_req_t &req) const noexcept;

    bs_display_metrics_t query_metrics() const noexcept;
    uint32_t max_tex_dim_2d() const noexcept;
    uint32_t max_tex_dim_3d() const noexcept;

private:
    const bs_temper_profile_t          *temper_;
    const bs_forge_window_service_v1_t *win_svc_;
};

} // namespace d3d8

#endif /* P_D3D8_CAPS_HPP */
