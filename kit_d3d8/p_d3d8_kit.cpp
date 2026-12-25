/*
 * d3d8.patron/kit_d3d8/p_d3d8_kit.cpp
 * Sealed C++20 ShaderKit facade over Blacksmith Forge "forge.shader.v1":
 * RAII Smelter module guards, single-stage AIR compilation, and linked VS+FS
 * graphics pair compilation (zero direct bs_smelter_* calls).
 */
#include "p_d3d8_kit.hpp"
#include "p_d3d8_kit_mir.hpp"

namespace d3d8 {
namespace {

inline constexpr uint32_t kAirOutCap = 262144u;

class SmelterModGuard final : NonCopyable {
public:
    explicit SmelterModGuard(const bs_forge_shader_service_v1_t *svc) noexcept
        : svc_(svc), mod_((svc && svc->vt && svc->vt->mod_create)
                          ? svc->vt->mod_create(svc->smelter) : nullptr) {}

    ~SmelterModGuard() noexcept {
        if (mod_ && svc_ && svc_->vt && svc_->vt->mod_destroy) svc_->vt->mod_destroy(mod_);
    }

    bs_smelter_mod_t *get() const noexcept { return mod_; }

    kit::Module *ops() const noexcept {
        if (!mod_ || !svc_ || !svc_->vt || !svc_->vt->mod_ops_ptr) return nullptr;
        return static_cast<kit::Module *>(svc_->vt->mod_ops_ptr(mod_));
    }

private:
    const bs_forge_shader_service_v1_t *svc_;
    bs_smelter_mod_t                   *mod_;
};

int finish_pair(const bs_forge_shader_service_v1_t *svc, SmelterModGuard &vg,
                SmelterModGuard &fg, AirPair &out) noexcept {
    if (!svc || !svc->vt || !svc->vt->mod_compile_gfx_pair) return P_D3D8_ERR_UNSUPP;
    if (!out.vs_air.resize(kAirOutCap) || !out.fs_air.resize(kAirOutCap)) return P_D3D8_ERR_OOM;
    bs_smelter_gfx_link_opts_t lopts{};
    lopts.color_att_mask = 1u;
    lopts.opt_level = 2u;
    lopts.target_air_ver = BS_SMELTER_TARGET_M40_AIR28;
    lopts.strict_verify = 1u;
    lopts.compile_flags = BS_SMELTER_COMPILE_FLAG_AUTO_EARLY_Z;
    bs_smelter_gfx_link_result_t lres{};
    int rc = svc->vt->mod_compile_gfx_pair(
        svc->smelter, vg.get(), fg.get(), &lopts,
        out.vs_air.data(), kAirOutCap, &out.vs_art,
        out.fs_air.data(), kAirOutCap, &out.fs_art, &lres);
    if (rc != BS_SMELTER_OK || out.vs_art.byte_len == 0u || out.fs_art.byte_len == 0u) {
        return P_D3D8_ERR_INVALID;
    }
    (void)out.vs_air.resize(out.vs_art.byte_len);
    (void)out.fs_air.resize(out.fs_art.byte_len);
    return P_D3D8_OK;
}

int finish_single(const bs_forge_shader_service_v1_t *svc, SmelterModGuard &g,
                  uint32_t stage, uint32_t words, AirModule &out) noexcept {
    if (!svc || !svc->vt || !svc->vt->mod_compile) return P_D3D8_ERR_UNSUPP;
    if (!out.air.resize(kAirOutCap)) return P_D3D8_ERR_OOM;
    bs_smelter_mod_compile_opts_t opts{};
    opts.stage = stage;
    opts.word_count = words;
    opts.opt_level = 2u;
    opts.target_air_ver = BS_SMELTER_TARGET_M40_AIR28;
    opts.strict_verify = 1u;
    if (stage == BS_SMELTER_STAGE_FS) opts.compile_flags = BS_SMELTER_COMPILE_FLAG_AUTO_EARLY_Z;
    int rc = svc->vt->mod_compile(svc->smelter, g.get(), &opts,
                                  out.air.data(), kAirOutCap, &out.art);
    if (rc != BS_SMELTER_OK || out.art.byte_len == 0u) return P_D3D8_ERR_INVALID;
    (void)out.air.resize(out.art.byte_len);
    return P_D3D8_OK;
}

} // namespace

bool ShaderKit::decode_fvf(uint32_t fvf, VtxDeclLayout &out) const noexcept {
    return kit::decode_fvf_layout(fvf, out);
}

bool ShaderKit::decode_vdecl(const uint32_t *tokens, uint32_t dwords,
                             VtxDeclLayout &out) const noexcept {
    return kit::decode_vdecl_layout(tokens, dwords, out);
}

} // namespace d3d8
