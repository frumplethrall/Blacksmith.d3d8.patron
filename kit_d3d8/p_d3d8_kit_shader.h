/*
 * d3d8.patron/kit_d3d8/p_d3d8_kit_shader.h
 * Sealed Pure-C23 Boundary for Direct3D 8 Private Smelter Lowering Kit.
 *
 * Translates D3D8 utility, fixed-function, and programmable shader states into
 * neutral Smelter modules and compiles them strictly via "forge.shader.v1".
 * ZERO C++ types, ZERO static inline, ZERO Metal headers, ZERO mutable globals.
 */
#ifndef P_D3D8_KIT_SHADER_H
#define P_D3D8_KIT_SHADER_H

#include "bs_bellows_mem_ops.h"
#include "bs_forge_shader_contract.h"
#include "bs_smelter.h"
#include "bs_tongs.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define P_D3D8_KIT_MAX_DECLS 11u

/* Forward-declared D3D8 PSO specialization key (defined in p_d3d8_internal.h) */
struct p_d3d8_pso_key;

typedef struct p_d3d8_kit_deps {
    bs_smelter_ctx_t                    *smelter;
    const bs_forge_shader_contract_v1_t *shader_vt;
    bs_mem_t                            *host_mem;
    uint32_t                             argbuf_slot; /* P_D3D8_SLOT_DRAW_ARGBUF (29u) */
    bs_tongs_slot_out_t                  slots[P_D3D8_KIT_MAX_DECLS];
} p_d3d8_kit_deps_t;

typedef struct p_d3d8_kit_compiled_pair {
    uint8_t              *vs_air; /* Bellows-allocated MTLB bytes (free with p_d3d8_kit_free_pair) */
    uint32_t              vs_len;
    bs_smelter_artifact_t vs_art;
    uint8_t              *fs_air; /* NULL for VS-only (rasterizer-discard) pipelines */
    uint32_t              fs_len;
    bs_smelter_artifact_t fs_art;
} p_d3d8_kit_compiled_pair_t;

/* Compile utility pass (PRESENT=4, PRESENT_GAMMA=5, CURSOR=6, PALETTE=7, BLIT=8) via Smelter. */
int  p_d3d8_kit_compile_util(const p_d3d8_kit_deps_t *deps, uint32_t pipe_kind,
                             p_d3d8_kit_compiled_pair_t *out);

/* Compile specialized D3D8 FFP (kind=0) or FFP_CLIP (kind=10) reading Tongs Tier-2 ArgBuf. */
int  p_d3d8_kit_compile_ffp(const p_d3d8_kit_deps_t *deps, const struct p_d3d8_pso_key *key,
                            p_d3d8_kit_compiled_pair_t *out);

void p_d3d8_kit_free_pair(bs_mem_t *host_mem, p_d3d8_kit_compiled_pair_t *pair);

#ifdef __cplusplus
}
#endif

#endif /* P_D3D8_KIT_SHADER_H */
