/*
 * d3d8.patron/src/p_d3d8_rpc.hpp
 * Encapsulated C++20 Guest RPC router with O(1) constexpr sub-op dispatch table.
 */
#ifndef P_D3D8_RPC_HPP
#define P_D3D8_RPC_HPP

#include "bs_abi_guest_rpc.h"
#include "p_d3d8_raii.hpp"
#include "p_d3d8_wire.h"

#include <cstdint>

namespace d3d8 {

class CapsOracle;
class DeviceMgr;
class ResourceMgr;
class ShaderMgr;
class StateMgr;
class DrawEngine;

struct RpcDeps {
    uint64_t          temper_gpu_bytes;
    const CapsOracle *caps;
    DeviceMgr        *devs;
    ResourceMgr      *res;
    ShaderMgr        *shaders;
    StateMgr         *state;
    DrawEngine       *draw;
};

struct RpcCall {
    uint32_t    sub_op;
    const void *in_buf;
    uint32_t    in_len;
    void       *out_buf;
    uint32_t    out_cap;
    uint32_t   *out_len;
};

class RpcRouter final : NonCopyable {
public:
    explicit RpcRouter(const RpcDeps &deps) noexcept;

    const bs_guest_rpc_service_v1_t *service() const noexcept;
    const CapsOracle *caps() const noexcept { return deps_.caps; }
    DeviceMgr *devs() const noexcept { return deps_.devs; }
    ResourceMgr *res() const noexcept { return deps_.res; }
    ShaderMgr *shaders() const noexcept { return deps_.shaders; }
    StateMgr *state() const noexcept { return deps_.state; }
    DrawEngine *draw() const noexcept { return deps_.draw; }
    int handle_ping(const p_d3d8_wire_ping_req_t *req,
                    p_d3d8_wire_ping_rep_t *out) const noexcept;
    int handle_batch_noop(const p_d3d8_wire_noop_req_t *req) noexcept;
    uint32_t batch_noop_count() const noexcept;

private:
    static int call_rpc_abi(void *ctx, uint32_t sub_op, const void *in_buf, uint32_t in_len,
                            void *out_buf, uint32_t out_cap, uint32_t *out_len);
    static int batch_rpc_abi(void *ctx, const uint8_t *stream, uint32_t stream_bytes);

    int dispatch_one(const RpcCall &call) noexcept;
    int exec_batch_stream(const uint8_t *stream, uint32_t stream_bytes) noexcept;

    bs_guest_rpc_service_v1_t svc_;
    mutable bs_lock_t         lock_;
    RpcDeps                   deps_;
    uint32_t                  batch_noops_;
};

} // namespace d3d8

#endif /* P_D3D8_RPC_HPP */
