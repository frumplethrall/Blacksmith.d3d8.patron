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
    out.vs_air.resize(kAirOutCap);
    out.fs_air.resize(kAirOutCap);
    if (out.vs_air.size() != kAirOutCap || out.fs_air.size() != kAirOutCap) return P_D3D8_ERR_NOMEM;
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
    out.air.resize(kAirOutCap);
    if (out.air.size() != kAirOutCap) return P_D3D8_ERR_NOMEM;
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

int ShaderKit::compile_util_pair(UtilShaderKind kind, AirPair &out) const noexcept {
    SmelterModGuard vg(svc_);
    SmelterModGuard fg(svc_);
    if (!vg.ops() || !fg.ops()) return P_D3D8_ERR_NOMEM;
    if (!kit::build_util_pair(kind, *vg.ops(), *fg.ops())) return P_D3D8_ERR_INVALID;
    return finish_pair(svc_, vg, fg, out);
}

int ShaderKit::compile_vs11(const VtxDeclLayout &decl, const uint32_t *func, uint32_t dwords,
                            uint32_t clip_mask, AirModule &out) const noexcept {
    SmelterModGuard g(svc_);
    if (!g.ops()) return P_D3D8_ERR_NOMEM;
    if (!kit::build_vs11_mod(decl, func, dwords, clip_mask, *g.ops())) return P_D3D8_ERR_INVALID;
    return finish_single(svc_, g, BS_SMELTER_STAGE_VS, dwords, out);
}

int ShaderKit::compile_ps1x(const uint32_t *func, uint32_t dwords, const FfpKey &tail,
                            AirModule &out) const noexcept {
    SmelterModGuard g(svc_);
    if (!g.ops()) return P_D3D8_ERR_NOMEM;
    if (!kit::build_ps1x_mod(func, dwords, tail, *g.ops())) return P_D3D8_ERR_INVALID;
    return finish_single(svc_, g, BS_SMELTER_STAGE_FS, dwords, out);
}

int ShaderKit::compile_ffp_pair(const FfpKey &key, const VtxDeclLayout *custom_decl,
                                AirPair &out) const noexcept {
    VtxDeclLayout fvf_decl{};
    const VtxDeclLayout *decl = custom_decl;
    if (!decl) {
        if (!kit::decode_fvf_layout(key.fvf, fvf_decl)) return P_D3D8_ERR_INVALID;
        decl = &fvf_decl;
    }
    SmelterModGuard vg(svc_);
    if (!vg.ops() || !kit::build_ffp_vs_mod(key, *decl, *vg.ops())) return P_D3D8_ERR_INVALID;
    if ((key.ffp_flags & kFfpFlagStandaloneVs) != 0u) {
        AirModule vs_only;
        int rc = finish_single(svc_, vg, BS_SMELTER_STAGE_VS, 1u, vs_only);
        if (rc != P_D3D8_OK) return rc;
        out.vs_air = static_cast<bs_mem::Vec<uint8_t> &&>(vs_only.air);
        out.vs_art = vs_only.art;
        out.fs_air.clear();
        return P_D3D8_OK;
    }
    SmelterModGuard fg(svc_);
    if (!fg.ops() || !kit::build_ffp_fs_mod(key, *fg.ops())) return P_D3D8_ERR_INVALID;
    return finish_pair(svc_, vg, fg, out);
}

} // namespace d3d8
