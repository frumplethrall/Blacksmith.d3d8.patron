/*
 * d3d8.patron/src/p_d3d8_rpc.cpp
 * Table-driven C++20 O(1) Guest RPC router for Direct3D 8 Patron.
 */
#include "p_d3d8_rpc.hpp"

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

constexpr std::array<RpcSlot, P_D3D8_OP_MAX> make_rpc_table() noexcept {
    std::array<RpcSlot, P_D3D8_OP_MAX> tbl{};
    tbl[P_D3D8_OP_PING] = {
        static_cast<uint32_t>(sizeof(p_d3d8_wire_ping_req_t)),
        static_cast<uint32_t>(sizeof(p_d3d8_wire_ping_rep_t)), &op_ping,
    };
    tbl[P_D3D8_OP_BATCH_NOOP] = {
        static_cast<uint32_t>(sizeof(p_d3d8_wire_noop_req_t)), 0u, &op_batch_noop,
    };
    return tbl;
}

constexpr auto kRpcTable = make_rpc_table();

} // namespace

RpcRouter::RpcRouter(const RpcDeps &deps) noexcept
    : svc_{}, lock_(BS_LOCK_INIT), temper_gpu_bytes_(deps.temper_gpu_bytes), batch_noops_(0u) {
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
