/*
 * d3d8.patron/kit_d3d8/src/p_d3d8_kit_shader.cpp
 * Pure-C23 extern "C" Entry Points for Direct3D 8 Private Smelter Lowering Kit.
 *
 * Strictly invokes Smelter compiler/linker/verifier passes via injected Forge
 * "forge.shader.v1" (Constitutional Gate #6) and allocates via Bellows.
 */
#include "p_d3d8_kit_internal.hpp"

#include <stddef.h>
#include <stdint.h>

namespace {

constexpr uint32_t kAirScratchCap = 512u * 1024u;

int compile_gfx_pair_to_out(const p_d3d8_kit_deps_t *deps, bs_smelter_mod_t *vmod,
                            bs_smelter_mod_t *fmod, uint32_t compile_flags,
                            p_d3d8_kit_compiled_pair_t *out) {
    uint8_t *vbuf = (uint8_t *)bs_mem_host_alloc(deps->host_mem, kAirScratchCap, 16u);
    uint8_t *fbuf = (uint8_t *)bs_mem_host_alloc(deps->host_mem, kAirScratchCap, 16u);
    if (!vbuf || !fbuf) {
        bs_mem_host_free(deps->host_mem, vbuf);
        bs_mem_host_free(deps->host_mem, fbuf);
        return BS_SMELTER_ERR_OVERFLOW;
    }

    bs_smelter_gfx_link_opts_t lopts;
    (void)bs_mem_zero(deps->host_mem, &lopts, sizeof(lopts));
    lopts.opt_level      = 2u;
    lopts.target_air_ver = BS_SMELTER_TARGET_M40_AIR28;
    lopts.strict_verify  = 1u;
    lopts.compile_flags  = compile_flags;

    bs_smelter_artifact_t vart, fart;
    bs_smelter_gfx_link_result_t lres;
    (void)bs_mem_zero(deps->host_mem, &vart, sizeof(vart));
    (void)bs_mem_zero(deps->host_mem, &fart, sizeof(fart));
    (void)bs_mem_zero(deps->host_mem, &lres, sizeof(lres));

    int rc = deps->shader_vt->mod_compile_gfx_pair(
        deps->smelter, vmod, fmod, &lopts,
        vbuf, kAirScratchCap, &vart,
        fbuf, kAirScratchCap, &fart, &lres);
    if (rc != BS_SMELTER_OK || vart.byte_len < 4u || fart.byte_len < 4u) {
        bs_mem_host_free(deps->host_mem, vbuf);
        bs_mem_host_free(deps->host_mem, fbuf);
        return (rc != BS_SMELTER_OK) ? rc : BS_SMELTER_ERR_VERIFY;
    }

    uint8_t *vs_exact = (uint8_t *)bs_mem_host_alloc(deps->host_mem, vart.byte_len, 16u);
    uint8_t *fs_exact = (uint8_t *)bs_mem_host_alloc(deps->host_mem, fart.byte_len, 16u);
    if (!vs_exact || !fs_exact) {
        bs_mem_host_free(deps->host_mem, vs_exact);
        bs_mem_host_free(deps->host_mem, fs_exact);
        bs_mem_host_free(deps->host_mem, vbuf);
        bs_mem_host_free(deps->host_mem, fbuf);
        return BS_SMELTER_ERR_OVERFLOW;
    }
    (void)bs_mem_copy(deps->host_mem, vs_exact, vart.byte_len, vbuf, vart.byte_len);
    (void)bs_mem_copy(deps->host_mem, fs_exact, fart.byte_len, fbuf, fart.byte_len);
    bs_mem_host_free(deps->host_mem, vbuf);
    bs_mem_host_free(deps->host_mem, fbuf);

    out->vs_air = vs_exact;
    out->vs_len = vart.byte_len;
    out->vs_art = vart;
    out->fs_air = fs_exact;
    out->fs_len = fart.byte_len;
    out->fs_art = fart;
    return BS_SMELTER_OK;
}

}  // namespace

extern "C" {

int p_d3d8_kit_compile_util(const p_d3d8_kit_deps_t *deps, uint32_t pipe_kind,
                            p_d3d8_kit_compiled_pair_t *out) {
    if (!deps || !deps->smelter || !deps->shader_vt || !out ||
        !deps->shader_vt->mod_create || !deps->shader_vt->mod_destroy ||
        !deps->shader_vt->mod_ops_ptr || !deps->shader_vt->mod_compile_gfx_pair) {
        return BS_SMELTER_ERR_INVALID;
    }
    (void)bs_mem_zero(deps->host_mem, out, sizeof(*out));

    bs_smelter_mod_t *vmod = deps->shader_vt->mod_create(deps->smelter);
    bs_smelter_mod_t *fmod = deps->shader_vt->mod_create(deps->smelter);
    if (!vmod || !fmod) {
        if (vmod) deps->shader_vt->mod_destroy(vmod);
        if (fmod) deps->shader_vt->mod_destroy(fmod);
        return BS_SMELTER_ERR_OVERFLOW;
    }

    auto *vm = static_cast<bs::smelter::Module *>(deps->shader_vt->mod_ops_ptr(vmod));
    auto *fm = static_cast<bs::smelter::Module *>(deps->shader_vt->mod_ops_ptr(fmod));
    int rc = BS_SMELTER_ERR_INVALID;
    if (vm && fm && p_d3d8_kit::build_util_pair(pipe_kind, *vm, *fm)) {
        rc = compile_gfx_pair_to_out(deps, vmod, fmod, BS_SMELTER_COMPILE_FLAG_AUTO_EARLY_Z, out);
    }
    deps->shader_vt->mod_destroy(vmod);
    deps->shader_vt->mod_destroy(fmod);
    return rc;
}

int p_d3d8_kit_compile_ffp(const p_d3d8_kit_deps_t *deps, const struct p_d3d8_pso_key *key,
                           p_d3d8_kit_compiled_pair_t *out) {
    (void)deps;
    (void)key;
    (void)out;
    return BS_SMELTER_ERR_INVALID;
}

void p_d3d8_kit_free_pair(bs_mem_t *host_mem, p_d3d8_kit_compiled_pair_t *pair) {
    if (!pair) return;
    if (pair->vs_air) bs_mem_host_free(host_mem, pair->vs_air);
    if (pair->fs_air) bs_mem_host_free(host_mem, pair->fs_air);
    (void)bs_mem_zero(host_mem, pair, sizeof(*pair));
}

}  // extern "C"
