/*
 * d3d8.patron/kit_d3d8/p_d3d8_kit.hpp
 * Sealed C++20 facade for Direct3D 8 native Metal 4 AIR compilation via
 * Blacksmith Forge "forge.shader.v1" (zero .metal files, zero bytecode loop).
 */
#ifndef P_D3D8_KIT_HPP
#define P_D3D8_KIT_HPP

#include "bs_bellows_mem_cpp.hpp"
#include "bs_forge_shader_contract.h"
#include "p_d3d8_raii.hpp"
#include "p_d3d8_shader_abi.hpp"
#include "p_d3d8_wire.h"

#include <cstdint>

namespace d3d8 {

struct AirModule {
    bs_mem::Vec<uint8_t>  air;
    bs_smelter_artifact_t art{};
};

struct AirPair {
    bs_mem::Vec<uint8_t>  vs_air;
    bs_mem::Vec<uint8_t>  fs_air;
    bs_smelter_artifact_t vs_art{};
    bs_smelter_artifact_t fs_art{};
};

class ShaderKit final : NonCopyable {
public:
    explicit ShaderKit(const bs_forge_shader_service_v1_t *svc) noexcept : svc_(svc) {}

    bool decode_fvf(uint32_t fvf, VtxDeclLayout &out) const noexcept;
    bool decode_vdecl(const uint32_t *tokens, uint32_t dwords,
                      VtxDeclLayout &out) const noexcept;

    int compile_util_pair(UtilShaderKind kind, AirPair &out) const noexcept;
    int compile_vs11(const VtxDeclLayout &decl, const uint32_t *func, uint32_t dwords,
                     uint32_t clip_mask, AirModule &out) const noexcept;
    int compile_ps1x(const uint32_t *func, uint32_t dwords, const FfpKey &tail,
                     AirModule &out) const noexcept;
    int compile_ffp_pair(const FfpKey &key, const VtxDeclLayout *custom_decl,
                         AirPair &out) const noexcept;

private:
    const bs_forge_shader_service_v1_t *svc_;
};

} // namespace d3d8

#endif /* P_D3D8_KIT_HPP */
