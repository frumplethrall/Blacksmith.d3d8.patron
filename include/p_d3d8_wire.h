/*
 * d3d8.patron/include/p_d3d8_wire.h
 * Pure-C23 fixed-layout POD wire contract shared between 32-bit i386 d3d8.dll
 * and the macOS arm64 d3d8.patron host over Blacksmith Guest RPC.
 *
 * ZERO static inline, ZERO C++ types, ZERO Win32/Metal/OS dependencies.
 */
#ifndef P_D3D8_WIRE_H
#define P_D3D8_WIRE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P_D3D8_WIRE_VERSION  1u
#define P_D3D8_CAP_DRIVER    "driver.d3d8"
#define P_D3D8_CAP_GUEST_RPC "guest.rpc.d3d8"

/* Official Microsoft DirectX 8.0 and DirectX 8.1 D3D_SDK_VERSION values. */
#define P_D3D8_SDK_VER_80    120u
#define P_D3D8_SDK_VER_81    220u

/* Direct3D 8 shader model version tokens (D3DPS_VERSION / D3DVS_VERSION). */
#define P_D3D8_VS_1_1_TOKEN  0xFFFE0101u
#define P_D3D8_PS_1_3_TOKEN  0xFFFF0103u
#define P_D3D8_PS_1_4_TOKEN  0xFFFF0104u

/* Portable status codes translated on the PE side into HRESULT values. */
#define P_D3D8_OK            0
#define P_D3D8_ERR_INVALID   (-1)
#define P_D3D8_ERR_NOMEM     (-2)
#define P_D3D8_ERR_NOTAVAIL  (-3)
#define P_D3D8_ERR_UNSUPP    (-4)
#define P_D3D8_ERR_DEVLOST   (-5)

/*
 * Reserved Guest RPC sub-opcode ranges:
 *   1..9   : Kind 2 core bridge diagnostics & batch verification
 *   10..19 : Kind 3 adapter, caps, display-mode & format queries
 *   20..29 : Kind 3 device/swapchain lifecycle, reset & present
 *   30..49 : Kind 4 buffers, textures, surfaces & 8-bit palettes
 *   50..59 : Kind 5 vertex/pixel shaders (Smelter AIR)
 *   60..99 : Kind 6 render state, TSS, state blocks, draws & patches
 */
enum p_d3d8_wire_op {
    P_D3D8_OP_NONE       = 0u,
    P_D3D8_OP_PING       = 1u,
    P_D3D8_OP_BATCH_NOOP = 2u,
    P_D3D8_OP_MAX        = 100u
};

/* Sub-op 1: synchronous bridge handshake & DX8.0/8.1 capability probe. */
typedef struct p_d3d8_wire_ping_req {
    uint32_t sdk_version; /* P_D3D8_SDK_VER_80 (120) or P_D3D8_SDK_VER_81 (220) */
    uint32_t nonce;       /* Caller echo nonce */
} p_d3d8_wire_ping_req_t;

typedef struct p_d3d8_wire_ping_rep {
    int32_t  status;           /* P_D3D8_OK on valid sdk_version */
    uint32_t wire_version;     /* P_D3D8_WIRE_VERSION */
    uint32_t echo_nonce;       /* Echoed request nonce */
    uint32_t max_vs_token;     /* P_D3D8_VS_1_1_TOKEN */
    uint32_t max_ps_token;     /* P_D3D8_PS_1_3_TOKEN (DX8.0) or P_D3D8_PS_1_4_TOKEN (DX8.1) */
    uint32_t batch_noop_count; /* Cumulative batched P_D3D8_OP_BATCH_NOOP count */
    uint64_t temper_gpu_bytes; /* Live Temper VRAM budget (0 if headless/unbound) */
} p_d3d8_wire_ping_rep_t;

/* Sub-op 2: fire-and-forget batched packet used to verify 64 KiB batch ring ordering. */
typedef struct p_d3d8_wire_noop_req {
    uint32_t delta;
    uint32_t reserved;
} p_d3d8_wire_noop_req_t;

static_assert(sizeof(p_d3d8_wire_ping_req_t) == 8u, "ping_req must be 8 bytes");
static_assert(sizeof(p_d3d8_wire_ping_rep_t) == 32u, "ping_rep must be 32 bytes");
static_assert(sizeof(p_d3d8_wire_noop_req_t) == 8u, "noop_req must be 8 bytes");

#ifdef __cplusplus
}
#endif

#endif /* P_D3D8_WIRE_H */
