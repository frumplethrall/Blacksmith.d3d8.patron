/*
 * d3d8.patron/src/p_d3d8_shaders_priv.hpp
 * Internal ShaderMgr::Impl layout shared between p_d3d8_shaders.cpp and
 * p_d3d8_shaders_resolve.cpp.
 */
#ifndef P_D3D8_SHADERS_PRIV_HPP
#define P_D3D8_SHADERS_PRIV_HPP

#include "p_d3d8_shaders.hpp"

namespace d3d8 {

struct VsSlot {
    uint32_t      dev_h, handle;
    VtxDeclLayout decl;
    bs_lib_id     lib{};
    bool          has_func;
};

struct PsTailKey {
    uint8_t alpha_test_en, alpha_func, fog_en, flat_shade;
    uint8_t tex_kind[6];
    uint8_t pad[2];

    bool eq(const PsTailKey &o) const noexcept {
        if (alpha_test_en != o.alpha_test_en || alpha_func != o.alpha_func ||
            fog_en != o.fog_en || flat_shade != o.flat_shade) return false;
        for (uint32_t s = 0u; s < 6u; ++s) {
            if (tex_kind[s] != o.tex_kind[s]) return false;
        }
        return true;
    }
};

struct PsVariant {
    PsTailKey key{};
    bs_lib_id lib{};
};

struct PsSlot {
    uint32_t                              dev_h, handle;
    bs_lib_id                             lib{};
    bs_mem::Vec<uint32_t>                 code;
    bs_mem::Vec<bs_mem::Unique<PsVariant>> variants;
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
    bs_mem::Vec<bs_mem::Unique<VsSlot>>        vs_slots;
    bs_mem::Vec<bs_mem::Unique<PsSlot>>        ps_slots;
    bs_mem::Vec<bs_mem::Unique<DevShaderBank>> banks;
    bs_mem::Vec<bs_mem::Unique<FfpCacheSlot>>  ffp_cache;
    LibPair                                    util_libs[kUtilCount]{};
    uint32_t                                   next_vs = 0u;
    uint32_t                                   next_ps = 0u;
    bool                                       util_ready = false;

    template <typename T>
    static void erase_at(bs_mem::Vec<bs_mem::Unique<T>> &v, size_t idx) noexcept {
        if (idx + 1u < v.size()) v[idx] = static_cast<bs_mem::Unique<T> &&>(v[v.size() - 1u]);
        v.pop_back();
    }

    DevShaderBank *find_bank(uint32_t dev_h) noexcept {
        for (size_t i = 0u; i < banks.size(); ++i) {
            if (banks[i] && banks[i]->dev_h == dev_h) return banks[i].get();
        }
        return nullptr;
    }

    PsSlot *find_ps_slot(uint32_t dev_h, uint32_t ps_h) noexcept {
        for (size_t i = 0u; i < ps_slots.size(); ++i) {
            PsSlot *s = ps_slots[i].get();
            if (s && s->dev_h == dev_h && s->handle == ps_h) return s;
        }
        return nullptr;
    }

    DevShaderBank *ensure_bank(uint32_t dev_h) noexcept {
        if (DevShaderBank *b = find_bank(dev_h)) return b;
        auto fresh = bs_mem::make_unique<DevShaderBank>();
        if (!fresh) return nullptr;
        bs_mem::zero_obj(*fresh);
        fresh->dev_h = dev_h;
        DevShaderBank *ptr = fresh.get();
        size_t prev = banks.size();
        banks.push_back(static_cast<bs_mem::Unique<DevShaderBank> &&>(fresh));
        return banks.size() > prev ? ptr : nullptr;
    }
};

} // namespace d3d8

#endif /* P_D3D8_SHADERS_PRIV_HPP */
