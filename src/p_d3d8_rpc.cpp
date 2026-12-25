/*
 * d3d8.patron/src/p_d3d8_rpc.cpp
 * Table-driven C++20 O(1) Guest RPC router for Direct3D 8 Patron.
 */
#include "p_d3d8_rpc.hpp"
#include "p_d3d8_caps.hpp"
#include "p_d3d8_device.hpp"
#include "p_d3d8_resources.hpp"
#include "p_d3d8_shaders.hpp"

#include "bs_bellows_mem_cpp.hpp"
#include "bs_forge_services_contract.h"

#include <array>

namespace d3d8 {
namespace {

using RpcHandlerFn = int (*)(RpcRouter &router, const RpcCall &call) noexcept;

struct RpcSlot {
    uint32_t     min_in;
    uint32_t     min_out;
    RpcHandlerFn fn;
};

int op_ping(RpcRouter &router, const RpcCall &call) noexcept {
    p_d3d8_wire_ping_req_t req;
    p_d3d8_wire_ping_rep_t rep;
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_ping_req_t *>(call.in_buf));
    int rc = router.handle_ping(&req, &rep);
    bs_mem::copy_obj(*static_cast<p_d3d8_wire_ping_rep_t *>(call.out_buf), rep);
    if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(rep));
    return rc;
}

int op_batch_noop(RpcRouter &router, const RpcCall &call) noexcept {
    p_d3d8_wire_noop_req_t req;
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_noop_req_t *>(call.in_buf));
    return router.handle_batch_noop(&req);
}

int write_status(const RpcCall &call, int32_t st, uint32_t val) noexcept {
    p_d3d8_wire_status_rep_t rep{st, val};
    bs_mem::copy_obj(*static_cast<p_d3d8_wire_status_rep_t *>(call.out_buf), rep);
    if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(rep));
    return BS_FORGE_OK;
}

template <typename Req, typename Rep, int (CapsOracle::*Fn)(const Req &, Rep &) const noexcept>
int op_caps_rr(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.caps()) return BS_FORGE_ERR_INVALID;
    Req req;
    Rep rep;
    bs_mem::copy_obj(req, *static_cast<const Req *>(call.in_buf));
    (r.caps()->*Fn)(req, rep);
    bs_mem::copy_obj(*static_cast<Rep *>(call.out_buf), rep);
    if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(Rep));
    return BS_FORGE_OK;
}

template <int (CapsOracle::*Fn)(const p_d3d8_wire_check_req_t &) const noexcept>
int op_caps_chk(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.caps()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_check_req_t req;
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_check_req_t *>(call.in_buf));
    return write_status(call, (r.caps()->*Fn)(req), 0u);
}

int op_adapter_id(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.caps()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_mode_req_t req;
    p_d3d8_wire_adapter_id_rep_t rep;
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_mode_req_t *>(call.in_buf));
    r.caps()->get_adapter_id(req.adapter, rep);
    bs_mem::copy_obj(*static_cast<p_d3d8_wire_adapter_id_rep_t *>(call.out_buf), rep);
    if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(rep));
    return BS_FORGE_OK;
}

int op_mode_count(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.caps()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_mode_req_t req;
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_mode_req_t *>(call.in_buf));
    return write_status(call, P_D3D8_OK, r.caps()->mode_count(req.adapter));
}

int op_cur_mode(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.caps()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_mode_req_t req;
    p_d3d8_wire_mode_rep_t rep;
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_mode_req_t *>(call.in_buf));
    r.caps()->current_mode(req.adapter, rep);
    bs_mem::copy_obj(*static_cast<p_d3d8_wire_mode_rep_t *>(call.out_buf), rep);
    if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(rep));
    return BS_FORGE_OK;
}

template <typename Req, typename Rep, int (DeviceMgr::*Fn)(const Req &, Rep &) noexcept>
int op_dev_rr(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.devs()) return BS_FORGE_ERR_INVALID;
    Req req;
    Rep rep;
    bs_mem::copy_obj(req, *static_cast<const Req *>(call.in_buf));
    (r.devs()->*Fn)(req, rep);
    bs_mem::copy_obj(*static_cast<Rep *>(call.out_buf), rep);
    if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(Rep));
    return BS_FORGE_OK;
}

template <typename Req, int (DeviceMgr::*Fn)(const Req &) noexcept>
int op_dev_st(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.devs()) return BS_FORGE_ERR_INVALID;
    Req req;
    bs_mem::copy_obj(req, *static_cast<const Req *>(call.in_buf));
    return write_status(call, (r.devs()->*Fn)(req), 0u);
}

int op_dev_destroy(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.devs()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_handle_req_t req;
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_handle_req_t *>(call.in_buf));
    return write_status(call, r.devs()->destroy_device(req.dev_h), 0u);
}

int op_sc_destroy(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.devs()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_handle_req_t req;
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_handle_req_t *>(call.in_buf));
    return write_status(call, r.devs()->destroy_swapchain(req.dev_h, req.obj_h), 0u);
}

int op_get_gamma(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.devs()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_handle_req_t req;
    p_d3d8_wire_gamma_t rep;
    bs_mem::zero_obj(rep);
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_handle_req_t *>(call.in_buf));
    int rc = r.devs()->get_gamma(req.dev_h, req.obj_h, rep);
    rep.reserved = static_cast<uint32_t>(rc);
    bs_mem::copy_obj(*static_cast<p_d3d8_wire_gamma_t *>(call.out_buf), rep);
    if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(rep));
    return BS_FORGE_OK;
}

template <typename Req, typename Rep, int (ResourceMgr::*Fn)(const Req &, Rep &) noexcept>
int op_res_rr(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.res()) return BS_FORGE_ERR_INVALID;
    Req req;
    Rep rep;
    bs_mem::zero_obj(rep);
    bs_mem::copy_obj(req, *static_cast<const Req *>(call.in_buf));
    (r.res()->*Fn)(req, rep);
    bs_mem::copy_obj(*static_cast<Rep *>(call.out_buf), rep);
    if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(Rep));
    return BS_FORGE_OK;
}

template <typename Req, int (ResourceMgr::*Fn)(const Req &) noexcept>
int op_res_st(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.res()) return BS_FORGE_ERR_INVALID;
    Req req;
    bs_mem::copy_obj(req, *static_cast<const Req *>(call.in_buf));
    return write_status(call, (r.res()->*Fn)(req), 0u);
}

int op_buf_destroy(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.res()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_handle_req_t req;
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_handle_req_t *>(call.in_buf));
    return write_status(call, r.res()->destroy_buf(req.dev_h, req.obj_h), 0u);
}

int op_tex_destroy(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.res()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_handle_req_t req;
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_handle_req_t *>(call.in_buf));
    return write_status(call, r.res()->destroy_tex(req.dev_h, req.obj_h), 0u);
}

int op_pal_get(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.res()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_handle_req_t req;
    p_d3d8_wire_palette_t rep;
    bs_mem::zero_obj(rep);
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_handle_req_t *>(call.in_buf));
    rep.reserved = static_cast<uint32_t>(r.res()->get_palette(req.dev_h, req.obj_h, rep));
    bs_mem::copy_obj(*static_cast<p_d3d8_wire_palette_t *>(call.out_buf), rep);
    if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(rep));
    return BS_FORGE_OK;
}

int op_pal_bind(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.res()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_handle_req_t req;
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_handle_req_t *>(call.in_buf));
    uint32_t cur = 0u;
    uint32_t do_set = (req.obj_h == 0xFFFFFFFFu) ? 0u : 1u;
    int rc = r.res()->bind_palette(req.dev_h, req.obj_h, do_set, cur);
    return write_status(call, rc, cur);
}

template <typename Req, typename Rep, int (ShaderMgr::*Fn)(const Req &, Rep &) noexcept>
int op_sh_rr(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.shaders()) return BS_FORGE_ERR_INVALID;
    Req req{};
    Rep rep{};
    bs_mem::copy_obj(req, *static_cast<const Req *>(call.in_buf));
    int rc = (r.shaders()->*Fn)(req, rep);
    bs_mem::copy_obj(*static_cast<Rep *>(call.out_buf), rep);
    *call.out_len = static_cast<uint32_t>(sizeof(rep));
    return rc == P_D3D8_OK ? BS_FORGE_OK : rc;
}

template <typename Req, int (ShaderMgr::*Fn)(const Req &) noexcept>
int op_sh_st(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.shaders()) return BS_FORGE_ERR_INVALID;
    Req req{};
    bs_mem::copy_obj(req, *static_cast<const Req *>(call.in_buf));
    return write_status(call, (r.shaders()->*Fn)(req), 0u);
}

template <int (ShaderMgr::*Fn)(uint32_t, uint32_t) noexcept>
int op_sh_destroy(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.shaders()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_handle_req_t req{};
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_handle_req_t *>(call.in_buf));
    return write_status(call, (r.shaders()->*Fn)(req.dev_h, req.obj_h), 0u);
}

template <int (ShaderMgr::*Fn)(uint32_t, uint32_t, uint32_t, uint32_t &) noexcept>
int op_sh_bind(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.shaders()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_handle_req_t req{};
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_handle_req_t *>(call.in_buf));
    uint32_t cur = 0u;
    uint32_t do_set = (req.obj_h == 0xFFFFFFFFu) ? 0u : 1u;
    int rc = (r.shaders()->*Fn)(req.dev_h, req.obj_h, do_set, cur);
    return write_status(call, rc, cur);
}

template <typename Req, typename Rep>
constexpr RpcSlot make_slot(RpcHandlerFn fn) noexcept {
    return {static_cast<uint32_t>(sizeof(Req)), static_cast<uint32_t>(sizeof(Rep)), fn};
}

constexpr void fill_shader_ops(std::array<RpcSlot, P_D3D8_OP_MAX> &tbl) noexcept {
    tbl[P_D3D8_OP_VS_CREATE] = make_slot<p_d3d8_wire_vs_create_req_t, p_d3d8_wire_res_rep_t>(
        &op_sh_rr<p_d3d8_wire_vs_create_req_t, p_d3d8_wire_res_rep_t, &ShaderMgr::create_vs>);
    tbl[P_D3D8_OP_VS_DESTROY] = make_slot<p_d3d8_wire_handle_req_t, p_d3d8_wire_status_rep_t>(
        &op_sh_destroy<&ShaderMgr::destroy_vs>);
    tbl[P_D3D8_OP_PS_CREATE] = make_slot<p_d3d8_wire_ps_create_req_t, p_d3d8_wire_res_rep_t>(
        &op_sh_rr<p_d3d8_wire_ps_create_req_t, p_d3d8_wire_res_rep_t, &ShaderMgr::create_ps>);
    tbl[P_D3D8_OP_PS_DESTROY] = make_slot<p_d3d8_wire_handle_req_t, p_d3d8_wire_status_rep_t>(
        &op_sh_destroy<&ShaderMgr::destroy_ps>);
    tbl[P_D3D8_OP_VS_SET_CONST] = make_slot<p_d3d8_wire_shader_const_t, p_d3d8_wire_status_rep_t>(
        &op_sh_st<p_d3d8_wire_shader_const_t, &ShaderMgr::set_vs_const>);
    tbl[P_D3D8_OP_VS_GET_CONST] = make_slot<p_d3d8_wire_const_get_req_t, p_d3d8_wire_shader_const_t>(
        &op_sh_rr<p_d3d8_wire_const_get_req_t, p_d3d8_wire_shader_const_t, &ShaderMgr::get_vs_const>);
    tbl[P_D3D8_OP_PS_SET_CONST] = make_slot<p_d3d8_wire_shader_const_t, p_d3d8_wire_status_rep_t>(
        &op_sh_st<p_d3d8_wire_shader_const_t, &ShaderMgr::set_ps_const>);
    tbl[P_D3D8_OP_PS_GET_CONST] = make_slot<p_d3d8_wire_const_get_req_t, p_d3d8_wire_shader_const_t>(
        &op_sh_rr<p_d3d8_wire_const_get_req_t, p_d3d8_wire_shader_const_t, &ShaderMgr::get_ps_const>);
    tbl[P_D3D8_OP_VS_BIND] = make_slot<p_d3d8_wire_handle_req_t, p_d3d8_wire_status_rep_t>(
        &op_sh_bind<&ShaderMgr::bind_vs>);
    tbl[P_D3D8_OP_PS_BIND] = make_slot<p_d3d8_wire_handle_req_t, p_d3d8_wire_status_rep_t>(
        &op_sh_bind<&ShaderMgr::bind_ps>);
    tbl[P_D3D8_OP_SHADER_WARM] = make_slot<p_d3d8_wire_shader_warm_req_t, p_d3d8_wire_status_rep_t>(
        &op_sh_rr<p_d3d8_wire_shader_warm_req_t, p_d3d8_wire_status_rep_t, &ShaderMgr::warm_shaders>);
}

constexpr std::array<RpcSlot, P_D3D8_OP_MAX> make_rpc_table() noexcept {
    std::array<RpcSlot, P_D3D8_OP_MAX> tbl{};
    tbl[P_D3D8_OP_PING] = make_slot<p_d3d8_wire_ping_req_t, p_d3d8_wire_ping_rep_t>(&op_ping);
    tbl[P_D3D8_OP_BATCH_NOOP] = {
        static_cast<uint32_t>(sizeof(p_d3d8_wire_noop_req_t)), 0u, &op_batch_noop,
    };
    tbl[P_D3D8_OP_GET_CAPS] = make_slot<p_d3d8_wire_caps_req_t, p_d3d8_wire_caps_rep_t>(
        &op_caps_rr<p_d3d8_wire_caps_req_t, p_d3d8_wire_caps_rep_t, &CapsOracle::get_caps>);
    tbl[P_D3D8_OP_GET_ADAPTER_ID] =
        make_slot<p_d3d8_wire_mode_req_t, p_d3d8_wire_adapter_id_rep_t>(&op_adapter_id);
    tbl[P_D3D8_OP_GET_MODE_COUNT] =
        make_slot<p_d3d8_wire_mode_req_t, p_d3d8_wire_status_rep_t>(&op_mode_count);
    tbl[P_D3D8_OP_ENUM_MODE] = make_slot<p_d3d8_wire_mode_req_t, p_d3d8_wire_mode_rep_t>(
        &op_caps_rr<p_d3d8_wire_mode_req_t, p_d3d8_wire_mode_rep_t, &CapsOracle::enum_mode>);
    tbl[P_D3D8_OP_GET_CUR_MODE] =
        make_slot<p_d3d8_wire_mode_req_t, p_d3d8_wire_mode_rep_t>(&op_cur_mode);
    tbl[P_D3D8_OP_CHECK_DEV_TYPE] = make_slot<p_d3d8_wire_check_req_t, p_d3d8_wire_status_rep_t>(
        &op_caps_chk<&CapsOracle::check_device_type>);
    tbl[P_D3D8_OP_CHECK_DEV_FMT] = make_slot<p_d3d8_wire_check_req_t, p_d3d8_wire_status_rep_t>(
        &op_caps_chk<&CapsOracle::check_device_format>);
    tbl[P_D3D8_OP_CHECK_DEPTH_MATCH] = make_slot<p_d3d8_wire_check_req_t, p_d3d8_wire_status_rep_t>(
        &op_caps_chk<&CapsOracle::check_depth_stencil_match>);
    tbl[P_D3D8_OP_CHECK_MULTISAMPLE] = make_slot<p_d3d8_wire_check_req_t, p_d3d8_wire_status_rep_t>(
        &op_caps_chk<&CapsOracle::check_multisample>);
    tbl[P_D3D8_OP_DEV_CREATE] = make_slot<p_d3d8_wire_dev_create_req_t, p_d3d8_wire_dev_rep_t>(
        &op_dev_rr<p_d3d8_wire_dev_create_req_t, p_d3d8_wire_dev_rep_t, &DeviceMgr::create_device>);
    tbl[P_D3D8_OP_DEV_DESTROY] =
        make_slot<p_d3d8_wire_handle_req_t, p_d3d8_wire_status_rep_t>(&op_dev_destroy);
    tbl[P_D3D8_OP_DEV_RESET] = make_slot<p_d3d8_wire_dev_reset_req_t, p_d3d8_wire_dev_rep_t>(
        &op_dev_rr<p_d3d8_wire_dev_reset_req_t, p_d3d8_wire_dev_rep_t, &DeviceMgr::reset_device>);
    tbl[P_D3D8_OP_DEV_PRESENT] = make_slot<p_d3d8_wire_present_req_t, p_d3d8_wire_status_rep_t>(
        &op_dev_st<p_d3d8_wire_present_req_t, &DeviceMgr::present>);
    tbl[P_D3D8_OP_DEV_SET_GAMMA] = make_slot<p_d3d8_wire_gamma_t, p_d3d8_wire_status_rep_t>(
        &op_dev_st<p_d3d8_wire_gamma_t, &DeviceMgr::set_gamma>);
    tbl[P_D3D8_OP_DEV_GET_GAMMA] =
        make_slot<p_d3d8_wire_handle_req_t, p_d3d8_wire_gamma_t>(&op_get_gamma);
    tbl[P_D3D8_OP_SWAPCHAIN_CREATE] = make_slot<p_d3d8_wire_dev_reset_req_t, p_d3d8_wire_dev_rep_t>(
        &op_dev_rr<p_d3d8_wire_dev_reset_req_t, p_d3d8_wire_dev_rep_t,
                   &DeviceMgr::create_swapchain>);
    tbl[P_D3D8_OP_SWAPCHAIN_DESTROY] =
        make_slot<p_d3d8_wire_handle_req_t, p_d3d8_wire_status_rep_t>(&op_sc_destroy);
    tbl[P_D3D8_OP_SWAPCHAIN_PRESENT] = make_slot<p_d3d8_wire_present_req_t, p_d3d8_wire_status_rep_t>(
        &op_dev_st<p_d3d8_wire_present_req_t, &DeviceMgr::present>);
    tbl[P_D3D8_OP_BUF_CREATE] = make_slot<p_d3d8_wire_buf_create_req_t, p_d3d8_wire_res_rep_t>(
        &op_res_rr<p_d3d8_wire_buf_create_req_t, p_d3d8_wire_res_rep_t, &ResourceMgr::create_buf>);
    tbl[P_D3D8_OP_BUF_DESTROY] =
        make_slot<p_d3d8_wire_handle_req_t, p_d3d8_wire_status_rep_t>(&op_buf_destroy);
    tbl[P_D3D8_OP_BUF_UPLOAD] = make_slot<p_d3d8_wire_buf_upload_req_t, p_d3d8_wire_status_rep_t>(
        &op_res_st<p_d3d8_wire_buf_upload_req_t, &ResourceMgr::upload_buf>);
    tbl[P_D3D8_OP_TEX_CREATE] = make_slot<p_d3d8_wire_tex_create_req_t, p_d3d8_wire_res_rep_t>(
        &op_res_rr<p_d3d8_wire_tex_create_req_t, p_d3d8_wire_res_rep_t, &ResourceMgr::create_tex>);
    tbl[P_D3D8_OP_TEX_DESTROY] =
        make_slot<p_d3d8_wire_handle_req_t, p_d3d8_wire_status_rep_t>(&op_tex_destroy);
    tbl[P_D3D8_OP_TEX_UPLOAD] = make_slot<p_d3d8_wire_tex_upload_req_t, p_d3d8_wire_status_rep_t>(
        &op_res_st<p_d3d8_wire_tex_upload_req_t, &ResourceMgr::upload_tex>);
    tbl[P_D3D8_OP_TEX_COPY_RECTS] = make_slot<p_d3d8_wire_tex_copy_req_t, p_d3d8_wire_status_rep_t>(
        &op_res_st<p_d3d8_wire_tex_copy_req_t, &ResourceMgr::copy_rects>);
    tbl[P_D3D8_OP_PALETTE_SET] = make_slot<p_d3d8_wire_palette_t, p_d3d8_wire_status_rep_t>(
        &op_res_st<p_d3d8_wire_palette_t, &ResourceMgr::set_palette>);
    tbl[P_D3D8_OP_PALETTE_GET] =
        make_slot<p_d3d8_wire_handle_req_t, p_d3d8_wire_palette_t>(&op_pal_get);
    tbl[P_D3D8_OP_PALETTE_BIND] =
        make_slot<p_d3d8_wire_handle_req_t, p_d3d8_wire_status_rep_t>(&op_pal_bind);
    tbl[P_D3D8_OP_RT_SET] = make_slot<p_d3d8_wire_rt_set_req_t, p_d3d8_wire_status_rep_t>(
        &op_res_st<p_d3d8_wire_rt_set_req_t, &ResourceMgr::set_rt>);
    fill_shader_ops(tbl);
    return tbl;
}

constexpr auto kRpcTable = make_rpc_table();

} // namespace

RpcRouter::RpcRouter(const RpcDeps &deps) noexcept
    : lock_(BS_LOCK_INIT), temper_gpu_bytes_(deps.temper_gpu_bytes),
      caps_(deps.caps), devs_(deps.devs), res_(deps.res), shaders_(deps.shaders) {
    bs_mem::zero_obj(svc_);
    batch_noops_ = 0u;
    svc_.size = static_cast<uint32_t>(sizeof(svc_));
    svc_.abi_version = BS_GUEST_RPC_ABI_V1;
    svc_.ctx = this;
    svc_.call = &RpcRouter::call_rpc_abi;
    svc_.exec_batch = &RpcRouter::batch_rpc_abi;
}

const bs_guest_rpc_service_v1_t *RpcRouter::service() const noexcept { return &svc_; }

int RpcRouter::handle_ping(const p_d3d8_wire_ping_req_t *req,
                           p_d3d8_wire_ping_rep_t *out) const noexcept {
    if (!req || !out) return BS_FORGE_ERR_INVALID;
    bs_mem::zero_obj(*out);
    bool is_dx80 = (req->sdk_version == P_D3D8_SDK_VER_80);
    bool is_dx81 = (req->sdk_version == P_D3D8_SDK_VER_81);
    if (!is_dx80 && !is_dx81) {
        out->status = P_D3D8_ERR_INVALID;
        return BS_FORGE_ERR_INVALID;
    }
    LockGuard guard(&lock_);
    out->status = P_D3D8_OK;
    out->wire_version = P_D3D8_WIRE_VERSION;
    out->echo_nonce = req->nonce;
    out->max_vs_token = P_D3D8_VS_1_1_TOKEN;
    out->max_ps_token = is_dx81 ? P_D3D8_PS_1_4_TOKEN : P_D3D8_PS_1_3_TOKEN;
    out->batch_noop_count = batch_noops_;
    out->temper_gpu_bytes = temper_gpu_bytes_;
    return BS_FORGE_OK;
}

int RpcRouter::dispatch_one(const RpcCall &call) noexcept {
    if (call.out_len) *call.out_len = 0u;
    if (call.sub_op >= kRpcTable.size()) return BS_FORGE_ERR_INVALID;
    const RpcSlot &slot = kRpcTable[call.sub_op];
    if (!slot.fn) return BS_FORGE_ERR_INVALID;
    if (slot.min_in > 0u && (!call.in_buf || call.in_len < slot.min_in)) {
        return BS_FORGE_ERR_INVALID;
    }
    if (slot.min_out > 0u && (!call.out_buf || call.out_cap < slot.min_out)) {
        return BS_FORGE_ERR_INVALID;
    }
    return slot.fn(*this, call);
}

int RpcRouter::call_rpc_abi(void *ctx, uint32_t sub_op, const void *in_buf, uint32_t in_len,
                            void *out_buf, uint32_t out_cap, uint32_t *out_len) {
    if (!ctx) return BS_FORGE_ERR_INVALID;
    RpcCall call{sub_op, in_buf, in_len, out_buf, out_cap, out_len};
    return static_cast<RpcRouter *>(ctx)->dispatch_one(call);
}

int RpcRouter::handle_batch_noop(const p_d3d8_wire_noop_req_t *req) noexcept {
    if (!req) return BS_FORGE_ERR_INVALID;
    LockGuard guard(&lock_);
    batch_noops_ += req->delta;
    return BS_FORGE_OK;
}

uint32_t RpcRouter::batch_noop_count() const noexcept {
    LockGuard guard(&lock_);
    return batch_noops_;
}

int RpcRouter::exec_batch_stream(const uint8_t *stream, uint32_t stream_bytes) noexcept {
    if (!stream && stream_bytes > 0u) return BS_FORGE_ERR_INVALID;
    uint32_t off = 0u;
    while (off < stream_bytes) {
        if (stream_bytes - off < sizeof(bs_guest_rpc_batch_hdr_t)) {
            return BS_FORGE_ERR_INVALID;
        }
        bs_guest_rpc_batch_hdr_t hdr;
        bs_mem::copy_obj(hdr, *reinterpret_cast<const bs_guest_rpc_batch_hdr_t *>(stream + off));
        off += static_cast<uint32_t>(sizeof(hdr));
        uint32_t align = BS_GUEST_RPC_BATCH_HDR_ALIGN - 1u;
        uint32_t aligned = (hdr.payload_bytes + align) & ~align;
        if (aligned < hdr.payload_bytes || stream_bytes - off < aligned) {
            return BS_FORGE_ERR_INVALID;
        }
        RpcCall call{hdr.sub_op, stream + off, hdr.payload_bytes, nullptr, 0u, nullptr};
        int rc = dispatch_one(call);
        if (rc != BS_FORGE_OK) return rc;
        off += aligned;
    }
    return BS_FORGE_OK;
}

int RpcRouter::batch_rpc_abi(void *ctx, const uint8_t *stream, uint32_t stream_bytes) {
    if (!ctx) return BS_FORGE_ERR_INVALID;
    return static_cast<RpcRouter *>(ctx)->exec_batch_stream(stream, stream_bytes);
}

} // namespace d3d8
