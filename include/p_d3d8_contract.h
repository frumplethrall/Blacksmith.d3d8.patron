/*
 * d3d8.patron/include/p_d3d8_contract.h
 * Sealed pure-C23 Public Service Contract for Direct3D 8 Patron ("d3d8.v1").
 *
 * ZERO Metal, Objective-C, Swift, C++, Win32, or Blacksmith internal headers.
 * ZERO static inline functions; ZERO mutable globals.
 */
#ifndef P_D3D8_CONTRACT_H
#define P_D3D8_CONTRACT_H

#include "bs_forge_services_contract.h"
#include "p_d3d8_wire.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P_D3D8_ABI_V1       1u
#define P_D3D8_SERVICE_NAME "d3d8.v1"

/* Opaque Direct3D 8 Patron host context handle. */
typedef struct p_d3d8_ctx p_d3d8_ctx_t;

typedef struct p_d3d8_service_v1 {
    uint32_t      size;        /* sizeof(p_d3d8_service_v1_t) */
    uint32_t      abi_version; /* P_D3D8_ABI_V1 */
    p_d3d8_ctx_t *ctx;

    /* Kind 2 bridge diagnostics (extended cleanly in Kinds 3-6). */
    int (*ping)(const p_d3d8_ctx_t *ctx, const p_d3d8_wire_ping_req_t *req,
                p_d3d8_wire_ping_rep_t *out_rep);
} p_d3d8_service_v1_t;

/* Sole Patron entry contract (wrapped by SDK p_plugin_entry.c -> bs_forge_plugin_get_abi_v1). */
const bs_forge_services_contract_v1_t *p_d3d8_get_contract_v1(void);

#ifdef __cplusplus
}
#endif

#endif /* P_D3D8_CONTRACT_H */
