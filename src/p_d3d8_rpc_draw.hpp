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
    int rc = (r.state()->*Fn)(req.dev_h, req.handle, rep);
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

} // namespace d3d8::rpc_draw

#endif /* P_D3D8_RPC_DRAW_HPP */
