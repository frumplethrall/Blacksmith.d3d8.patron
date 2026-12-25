/*
 * d3d8.patron/src/p_d3d8_rpc_draw.hpp
 * Compile-time constexpr Group E (opcodes 60..88) RPC wrappers for StateMgr
 * and DrawEngine, included strictly by p_d3d8_rpc.cpp.
 */
#ifndef P_D3D8_RPC_DRAW_HPP
#define P_D3D8_RPC_DRAW_HPP

#include "p_d3d8_draw.hpp"
#include "p_d3d8_state.hpp"

namespace d3d8::rpc_draw {

inline int write_opt_status(const RpcCall &call, int32_t st, uint32_t val) noexcept {
    if (call.out_buf && call.out_cap >= sizeof(p_d3d8_wire_status_rep_t)) {
        p_d3d8_wire_status_rep_t rep{st, val};
        bs_mem::copy_obj(*static_cast<p_d3d8_wire_status_rep_t *>(call.out_buf), rep);
        if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(rep));
    }
    return BS_FORGE_OK;
}

template <typename Req, int (StateMgr::*Fn)(const Req &) noexcept>
int op_st_set(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.state()) return BS_FORGE_ERR_INVALID;
    Req req;
    bs_mem::copy_obj(req, *static_cast<const Req *>(call.in_buf));
    return write_opt_status(call, (r.state()->*Fn)(req), 0u);
}

template <typename Req, int (StateMgr::*Fn)(const Req &, uint32_t &) noexcept>
int op_st_val(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.state()) return BS_FORGE_ERR_INVALID;
    Req req;
    uint32_t val = 0u;
    bs_mem::copy_obj(req, *static_cast<const Req *>(call.in_buf));
    return write_opt_status(call, (r.state()->*Fn)(req, val), val);
}

template <typename Req, typename Rep, int (StateMgr::*Fn)(const Req &, Rep &) noexcept>
int op_st_rr(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.state()) return BS_FORGE_ERR_INVALID;
    Req req;
    Rep rep{};
    bs_mem::copy_obj(req, *static_cast<const Req *>(call.in_buf));
    int rc = (r.state()->*Fn)(req, rep);
    if (call.out_buf && call.out_cap >= sizeof(Rep)) {
        bs_mem::copy_obj(*static_cast<Rep *>(call.out_buf), rep);
        if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(Rep));
    }
    return (rc == P_D3D8_OK) ? BS_FORGE_OK : BS_FORGE_ERR_INVALID;
}

template <typename Rep, int (StateMgr::*Fn)(uint32_t, Rep &) noexcept>
int op_st_h1(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.state()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_handle_req_t req;
    Rep rep{};
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_handle_req_t *>(call.in_buf));
    int rc = (r.state()->*Fn)(req.dev_h, rep);
    bs_mem::copy_obj(*static_cast<Rep *>(call.out_buf), rep);
    if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(Rep));
    return (rc == P_D3D8_OK) ? BS_FORGE_OK : BS_FORGE_ERR_INVALID;
}

template <typename Rep, int (StateMgr::*Fn)(uint32_t, uint32_t, Rep &) noexcept>
int op_st_h2(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.state()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_handle_req_t req;
    Rep rep{};
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_handle_req_t *>(call.in_buf));
    int rc = (r.state()->*Fn)(req.dev_h, req.obj_h, rep);
    bs_mem::copy_obj(*static_cast<Rep *>(call.out_buf), rep);
    if (call.out_len) *call.out_len = static_cast<uint32_t>(sizeof(Rep));
    return (rc == P_D3D8_OK) ? BS_FORGE_OK : BS_FORGE_ERR_INVALID;
}

template <typename Req, int (DrawEngine::*Fn)(const Req &) noexcept>
int op_dr_req(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.draw()) return BS_FORGE_ERR_INVALID;
    Req req;
    bs_mem::copy_obj(req, *static_cast<const Req *>(call.in_buf));
    return write_opt_status(call, (r.draw()->*Fn)(req), 0u);
}

template <int (DrawEngine::*Fn)(uint32_t) noexcept>
int op_dr_dev(RpcRouter &r, const RpcCall &call) noexcept {
    if (!r.draw()) return BS_FORGE_ERR_INVALID;
    p_d3d8_wire_handle_req_t req;
    bs_mem::copy_obj(req, *static_cast<const p_d3d8_wire_handle_req_t *>(call.in_buf));
    return write_opt_status(call, (r.draw()->*Fn)(req.dev_h), 0u);
}

template <typename Slot, typename Req, typename Rep>
constexpr Slot mk_req(decltype(Slot::fn) fn) noexcept {
    return {static_cast<uint32_t>(sizeof(Req)), static_cast<uint32_t>(sizeof(Rep)), fn};
}

template <typename Slot, typename Req>
constexpr Slot mk_opt(decltype(Slot::fn) fn) noexcept {
    return {static_cast<uint32_t>(sizeof(Req)), 0u, fn};
}

template <typename Tbl>
constexpr void fill_draw_ops(Tbl &tbl) noexcept {
    using S = typename Tbl::value_type;
    using St = p_d3d8_wire_status_rep_t;
    using Hq = p_d3d8_wire_handle_req_t;
    tbl[P_D3D8_OP_SCENE_BEGIN] = mk_opt<S, Hq>(&op_dr_dev<&DrawEngine::scene_begin>);
    tbl[P_D3D8_OP_SCENE_END] = mk_opt<S, Hq>(&op_dr_dev<&DrawEngine::scene_end>);
    tbl[P_D3D8_OP_CLEAR] = mk_opt<S, p_d3d8_wire_clear_req_t>(
        &op_dr_req<p_d3d8_wire_clear_req_t, &DrawEngine::clear>);
    tbl[P_D3D8_OP_RS_SET] = mk_opt<S, p_d3d8_wire_rs_req_t>(
        &op_st_set<p_d3d8_wire_rs_req_t, &StateMgr::set_rs>);
    tbl[P_D3D8_OP_RS_GET] = mk_req<S, p_d3d8_wire_rs_req_t, St>(
        &op_st_val<p_d3d8_wire_rs_req_t, &StateMgr::get_rs>);
    tbl[P_D3D8_OP_TSS_SET] = mk_opt<S, p_d3d8_wire_tss_req_t>(
        &op_st_set<p_d3d8_wire_tss_req_t, &StateMgr::set_tss>);
    tbl[P_D3D8_OP_TSS_GET] = mk_req<S, p_d3d8_wire_tss_req_t, St>(
        &op_st_val<p_d3d8_wire_tss_req_t, &StateMgr::get_tss>);
    tbl[P_D3D8_OP_XFORM_SET] = mk_opt<S, p_d3d8_wire_xform_req_t>(
        &op_st_set<p_d3d8_wire_xform_req_t, &StateMgr::set_xform>);
    tbl[P_D3D8_OP_XFORM_GET] = mk_req<S, p_d3d8_wire_xform_req_t, p_d3d8_wire_xform_req_t>(
        &op_st_rr<p_d3d8_wire_xform_req_t, p_d3d8_wire_xform_req_t, &StateMgr::get_xform>);
    tbl[P_D3D8_OP_VIEWPORT_SET] = mk_opt<S, p_d3d8_wire_viewport_t>(
        &op_st_set<p_d3d8_wire_viewport_t, &StateMgr::set_viewport>);
    tbl[P_D3D8_OP_VIEWPORT_GET] = mk_req<S, Hq, p_d3d8_wire_viewport_t>(
        &op_st_h1<p_d3d8_wire_viewport_t, &StateMgr::get_viewport>);
    tbl[P_D3D8_OP_MATERIAL_SET] = mk_opt<S, p_d3d8_wire_material_t>(
        &op_st_set<p_d3d8_wire_material_t, &StateMgr::set_material>);
    tbl[P_D3D8_OP_MATERIAL_GET] = mk_req<S, Hq, p_d3d8_wire_material_t>(
        &op_st_h1<p_d3d8_wire_material_t, &StateMgr::get_material>);
    tbl[P_D3D8_OP_LIGHT_SET] = mk_opt<S, p_d3d8_wire_light_t>(
        &op_st_set<p_d3d8_wire_light_t, &StateMgr::set_light>);
    tbl[P_D3D8_OP_LIGHT_GET] = mk_req<S, Hq, p_d3d8_wire_light_t>(
        &op_st_h2<p_d3d8_wire_light_t, &StateMgr::get_light>);
    tbl[P_D3D8_OP_LIGHT_ENABLE] = mk_opt<S, p_d3d8_wire_rs_req_t>(
        &op_st_val<p_d3d8_wire_rs_req_t, &StateMgr::light_enable>);
    tbl[P_D3D8_OP_CLIP_PLANE_SET] = mk_opt<S, p_d3d8_wire_clip_plane_t>(
        &op_st_set<p_d3d8_wire_clip_plane_t, &StateMgr::set_clip_plane>);
    tbl[P_D3D8_OP_CLIP_PLANE_GET] = mk_req<S, Hq, p_d3d8_wire_clip_plane_t>(
        &op_st_h2<p_d3d8_wire_clip_plane_t, &StateMgr::get_clip_plane>);
    tbl[P_D3D8_OP_TEX_BIND] = mk_opt<S, p_d3d8_wire_tss_req_t>(
        &op_st_val<p_d3d8_wire_tss_req_t, &StateMgr::bind_tex>);
    tbl[P_D3D8_OP_STREAM_SET] = mk_opt<S, p_d3d8_wire_stream_req_t>(
        &op_st_rr<p_d3d8_wire_stream_req_t, p_d3d8_wire_stream_req_t, &StateMgr::set_stream>);
    tbl[P_D3D8_OP_INDICES_SET] = mk_opt<S, p_d3d8_wire_stream_req_t>(
        &op_st_rr<p_d3d8_wire_stream_req_t, p_d3d8_wire_stream_req_t, &StateMgr::set_indices>);
    tbl[P_D3D8_OP_SB_CMD] = mk_req<S, p_d3d8_wire_rs_req_t, St>(
        &op_st_val<p_d3d8_wire_rs_req_t, &StateMgr::state_block_cmd>);
    tbl[P_D3D8_OP_DRAW_PRIM] = mk_opt<S, p_d3d8_wire_draw_req_t>(
        &op_dr_req<p_d3d8_wire_draw_req_t, &DrawEngine::draw_prim>);
    tbl[P_D3D8_OP_DRAW_INDEXED] = mk_opt<S, p_d3d8_wire_draw_req_t>(
        &op_dr_req<p_d3d8_wire_draw_req_t, &DrawEngine::draw_indexed>);
    tbl[P_D3D8_OP_DRAW_PRIM_UP] = mk_req<S, p_d3d8_wire_draw_up_req_t, St>(
        &op_dr_req<p_d3d8_wire_draw_up_req_t, &DrawEngine::draw_prim_up>);
    tbl[P_D3D8_OP_DRAW_INDEXED_UP] = mk_req<S, p_d3d8_wire_draw_up_req_t, St>(
        &op_dr_req<p_d3d8_wire_draw_up_req_t, &DrawEngine::draw_indexed_up>);
    tbl[P_D3D8_OP_PROCESS_VERTICES] = mk_req<S, p_d3d8_wire_proc_vtx_req_t, St>(
        &op_dr_req<p_d3d8_wire_proc_vtx_req_t, &DrawEngine::process_vertices>);
    tbl[P_D3D8_OP_PATCH_DRAW] = mk_req<S, p_d3d8_wire_patch_req_t, St>(
        &op_dr_req<p_d3d8_wire_patch_req_t, &DrawEngine::patch_draw>);
    tbl[P_D3D8_OP_READBACK_RT] = mk_req<S, p_d3d8_wire_readback_req_t, St>(
        &op_dr_req<p_d3d8_wire_readback_req_t, &DrawEngine::readback_rt>);
}

} // namespace d3d8::rpc_draw

#endif /* P_D3D8_RPC_DRAW_HPP */
