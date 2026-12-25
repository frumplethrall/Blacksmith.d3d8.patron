/*
 * d3d8.patron/src/p_d3d8_shaders.cpp
 * Opaque Direct3D 8 shader manager: Metal 4 MTLLibrary lifecycle via
 * forge.shader.v1, custom vs_1_1 / ps_1_x tables (odd VS handles), constant
 * banks, binding, and cached utility / FFP AIR pairs.
 */
#include "p_d3d8_shaders.hpp"
#include "p_d3d8_device.hpp"

namespace d3d8 {

struct VsSlot {
    uint32_t      dev_h, handle;
    VtxDeclLayout decl;
    bs_lib_id     lib{};
    bool          has_func;
};

struct PsSlot {
    uint32_t             dev_h, handle;
    bs_lib_id            lib{};
    bs_mem::Vec<uint32_t> code;
};

struct DevShaderBank {
    uint32_t dev_h, active_vs, active_ps;
    float    vs_c[kMaxVsConsts * 4u];
    float    ps_c[kMaxPsConsts * 4u];
};

struct FfpCacheSlot {
    uint64_t key_hash;
    FfpKey   key;
    LibPair  libs;
};

struct ShaderMgr::Impl {
    bs_mem::Vec<VsSlot>       vs_slots;
    bs_mem::Vec<PsSlot>       ps_slots;
    bs_mem::Vec<DevShaderBank> banks;
    bs_mem::Vec<FfpCacheSlot> ffp_cache;
    LibPair                   util_libs[kUtilCount]{};
    uint32_t                  next_vs = 0u;
    uint32_t                  next_ps = 0u;
    bool                      util_ready = false;

    DevShaderBank *find_bank(uint32_t dev_h) noexcept {
        for (size_t i = 0u; i < banks.size(); ++i) {
            if (banks[i].dev_h == dev_h) return &banks[i];
        }
        return nullptr;
    }

    DevShaderBank *ensure_bank(uint32_t dev_h) noexcept {
        if (DevShaderBank *b = find_bank(dev_h)) return b;
        DevShaderBank fresh{};
        fresh.dev_h = dev_h;
        size_t prev = banks.size();
        banks.push_back(fresh);
        return banks.size() > prev ? &banks[prev] : nullptr;
    }
};

ShaderMgr::ShaderMgr(const ShaderDeps &deps) noexcept
    : shader_(deps.shader), sync_(deps.sync), devs_(deps.devs),
      kit_(deps.shader), lock_(BS_LOCK_INIT), impl_(bs_mem::make_unique<Impl>()) {}

ShaderMgr::~ShaderMgr() noexcept {
    if (!impl_) return;
    for (size_t i = 0u; i < impl_->vs_slots.size(); ++i) release_lib(impl_->vs_slots[i].lib);
    for (size_t i = 0u; i < impl_->ps_slots.size(); ++i) release_lib(impl_->ps_slots[i].lib);
    for (size_t i = 0u; i < impl_->ffp_cache.size(); ++i) {
        release_lib(impl_->ffp_cache[i].libs.vs_lib);
        release_lib(impl_->ffp_cache[i].libs.fs_lib);
    }
    for (uint32_t u = 0u; u < kUtilCount; ++u) {
        release_lib(impl_->util_libs[u].vs_lib);
        release_lib(impl_->util_libs[u].fs_lib);
    }
}

uint64_t ShaderMgr::retire_serial() const noexcept {
    return (sync_ && sync_->vt && sync_->vt->submitted_serial)
        ? sync_->vt->submitted_serial(sync_->sync) : 0ull;
}

bs_lib_id ShaderMgr::submit_air_lib(const bs_mem::Vec<uint8_t> &air) const noexcept {
    if (!shader_ || !shader_->vt || !shader_->vt->submit_lib || air.empty()) return {};
    bs_lib_id lid = shader_->vt->submit_lib(shader_->shader, BS_CORE_LIB_FLAG_AIR_BINARY, 0u,
                                            air.data(), static_cast<uint32_t>(air.size()));
    if (!BS_LIB_ID_IS_VALID(lid)) return {};
    if (shader_->vt->flush_compiles) shader_->vt->flush_compiles(shader_->shader);
    if (shader_->vt->is_lib_ready && shader_->vt->is_lib_ready(shader_->shader, lid) != 1) {
        release_lib(lid);
        return {};
    }
    return lid;
}

void ShaderMgr::release_lib(bs_lib_id &lid) const noexcept {
    if (!BS_LIB_ID_IS_VALID(lid)) return;
    if (shader_ && shader_->vt && shader_->vt->destroy_lib) {
        shader_->vt->destroy_lib(shader_->shader, lid, retire_serial());
    }
    lid = {};
}

} // namespace d3d8
