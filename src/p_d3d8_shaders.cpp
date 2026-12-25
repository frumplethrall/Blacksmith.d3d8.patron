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

ShaderMgr::ShaderMgr(const ShaderDeps &deps) noexcept
    : shader_(deps.shader), sync_(deps.sync), devs_(deps.devs),
      kit_(deps.shader), lock_(BS_LOCK_INIT), impl_(bs_mem::make_unique<Impl>()) {}

ShaderMgr::~ShaderMgr() noexcept {
    if (!impl_) return;
    for (size_t i = 0u; i < impl_->vs_slots.size(); ++i) release_lib(impl_->vs_slots[i]->lib);
    for (size_t i = 0u; i < impl_->ps_slots.size(); ++i) release_lib(impl_->ps_slots[i]->lib);
    for (size_t i = 0u; i < impl_->ffp_cache.size(); ++i) {
        release_lib(impl_->ffp_cache[i]->libs.vs_lib);
        release_lib(impl_->ffp_cache[i]->libs.fs_lib);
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

int ShaderMgr::create_vs(const p_d3d8_wire_vs_create_req_t &req,
                         p_d3d8_wire_res_rep_t &out) noexcept {
    bs_mem::zero_obj(out);
    if (!impl_ || !devs_ || !devs_->has_device(req.dev_h)) return P_D3D8_ERR_INVALID;
    if (req.decl_ptr == 0ull || req.decl_dwords == 0u || req.decl_dwords > 512u) {
        return P_D3D8_ERR_INVALID;
    }
    auto slot = bs_mem::make_unique<VsSlot>();
    if (!slot) return P_D3D8_ERR_NOMEM;
    bs_mem::zero_obj(*slot);
    slot->dev_h = req.dev_h;
    const auto *decl_p = reinterpret_cast<const uint32_t *>(static_cast<uintptr_t>(req.decl_ptr));
    if (!kit_.decode_vdecl(decl_p, req.decl_dwords, slot->decl)) return P_D3D8_ERR_INVALID;
    if (req.func_ptr != 0ull) {
        if (req.func_dwords < 2u || req.func_dwords > 1024u) return P_D3D8_ERR_INVALID;
        const auto *fp = reinterpret_cast<const uint32_t *>(static_cast<uintptr_t>(req.func_ptr));
        AirModule air;
        int rc = kit_.compile_vs11(slot->decl, fp, req.func_dwords, 0u, air);
        if (rc != P_D3D8_OK) return rc;
        slot->lib = submit_air_lib(air.air);
        if (!BS_LIB_ID_IS_VALID(slot->lib)) return P_D3D8_ERR_INVALID;
        slot->has_func = true;
    }
    LockGuard g(&lock_);
    DevShaderBank *bank = impl_->ensure_bank(req.dev_h);
    if (!bank) {
        release_lib(slot->lib);
        return P_D3D8_ERR_NOMEM;
    }
    uint32_t handle = 0x10000001u | ((++impl_->next_vs) << 1u);
    slot->handle = handle;
    for (uint32_t c = 0u; c < slot->decl.const_count; ++c) {
        uint32_t reg = slot->decl.consts[c].reg;
        if (reg < kMaxVsConsts) {
            bs_mem_copy(nullptr, bank->vs_c + reg * 4u, 16u, slot->decl.consts[c].val, 16u);
        }
    }
    size_t prev = impl_->vs_slots.size();
    impl_->vs_slots.push_back(static_cast<bs_mem::Unique<VsSlot> &&>(slot));
    if (impl_->vs_slots.size() == prev) {
        release_lib(slot->lib);
        return P_D3D8_ERR_NOMEM;
    }
    out.handle = handle;
    return P_D3D8_OK;
}

int ShaderMgr::destroy_vs(uint32_t dev_h, uint32_t vs_h) noexcept {
    if (!impl_) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    for (size_t i = 0u; i < impl_->vs_slots.size(); ++i) {
        if (impl_->vs_slots[i]->dev_h == dev_h && impl_->vs_slots[i]->handle == vs_h) {
            release_lib(impl_->vs_slots[i]->lib);
            Impl::erase_at(impl_->vs_slots, i);
            if (DevShaderBank *b = impl_->find_bank(dev_h); b && b->active_vs == vs_h) {
                b->active_vs = 0u;
            }
            return P_D3D8_OK;
        }
    }
    return P_D3D8_ERR_INVALID;
}

int ShaderMgr::create_ps(const p_d3d8_wire_ps_create_req_t &req,
                         p_d3d8_wire_res_rep_t &out) noexcept {
    bs_mem::zero_obj(out);
    if (!impl_ || !devs_ || !devs_->has_device(req.dev_h)) return P_D3D8_ERR_INVALID;
    if (req.func_ptr == 0ull || req.func_dwords < 2u || req.func_dwords > 1024u) {
        return P_D3D8_ERR_INVALID;
    }
    const auto *fp = reinterpret_cast<const uint32_t *>(static_cast<uintptr_t>(req.func_ptr));
    FfpKey tail{};
    AirModule air;
    int rc = kit_.compile_ps1x(fp, req.func_dwords, tail, air);
    if (rc != P_D3D8_OK) return rc;
    bs_lib_id lid = submit_air_lib(air.air);
    if (!BS_LIB_ID_IS_VALID(lid)) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    if (!impl_->ensure_bank(req.dev_h)) {
        release_lib(lid);
        return P_D3D8_ERR_NOMEM;
    }
    auto slot = bs_mem::make_unique<PsSlot>();
    if (!slot) {
        release_lib(lid);
        return P_D3D8_ERR_NOMEM;
    }
    uint32_t handle = 0x20000001u | ((++impl_->next_ps) << 1u);
    slot->dev_h = req.dev_h;
    slot->handle = handle;
    slot->lib = lid;
    slot->code.resize(req.func_dwords);
    if (slot->code.size() == req.func_dwords) {
        bs_mem_copy(nullptr, slot->code.data(), req.func_dwords * 4u, fp, req.func_dwords * 4u);
    }
    size_t prev = impl_->ps_slots.size();
    impl_->ps_slots.push_back(static_cast<bs_mem::Unique<PsSlot> &&>(slot));
    if (impl_->ps_slots.size() == prev) {
        release_lib(lid);
        return P_D3D8_ERR_NOMEM;
    }
    out.handle = handle;
    return P_D3D8_OK;
}

int ShaderMgr::destroy_ps(uint32_t dev_h, uint32_t ps_h) noexcept {
    if (!impl_) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    for (size_t i = 0u; i < impl_->ps_slots.size(); ++i) {
        if (impl_->ps_slots[i]->dev_h == dev_h && impl_->ps_slots[i]->handle == ps_h) {
            release_lib(impl_->ps_slots[i]->lib);
            Impl::erase_at(impl_->ps_slots, i);
            if (DevShaderBank *b = impl_->find_bank(dev_h); b && b->active_ps == ps_h) {
                b->active_ps = 0u;
            }
            return P_D3D8_OK;
        }
    }
    return P_D3D8_ERR_INVALID;
}

int ShaderMgr::set_vs_const(const p_d3d8_wire_shader_const_t &req) noexcept {
    if (!impl_ || !devs_ || !devs_->has_device(req.dev_h)) return P_D3D8_ERR_INVALID;
    if (req.vec4_count == 0u || req.start_reg >= kMaxVsConsts ||
        req.vec4_count > kMaxVsConsts - req.start_reg) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    DevShaderBank *b = impl_->ensure_bank(req.dev_h);
    if (!b) return P_D3D8_ERR_NOMEM;
    bs_mem_copy(nullptr, b->vs_c + req.start_reg * 4u, req.vec4_count * 16u,
                req.data, req.vec4_count * 16u);
    return P_D3D8_OK;
}

int ShaderMgr::get_vs_const(const p_d3d8_wire_const_get_req_t &req,
                            p_d3d8_wire_shader_const_t &out) noexcept {
    bs_mem::zero_obj(out);
    if (!impl_ || !devs_ || !devs_->has_device(req.dev_h)) return P_D3D8_ERR_INVALID;
    if (req.vec4_count == 0u || req.start_reg >= kMaxVsConsts ||
        req.vec4_count > kMaxVsConsts - req.start_reg) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    out.dev_h = req.dev_h;
    out.start_reg = req.start_reg;
    out.vec4_count = req.vec4_count;
    if (const DevShaderBank *b = impl_->find_bank(req.dev_h)) {
        bs_mem_copy(nullptr, out.data, req.vec4_count * 16u,
                    b->vs_c + req.start_reg * 4u, req.vec4_count * 16u);
    }
    return P_D3D8_OK;
}

int ShaderMgr::set_ps_const(const p_d3d8_wire_shader_const_t &req) noexcept {
    if (!impl_ || !devs_ || !devs_->has_device(req.dev_h)) return P_D3D8_ERR_INVALID;
    if (req.vec4_count == 0u || req.start_reg >= kMaxPsConsts ||
        req.vec4_count > kMaxPsConsts - req.start_reg) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    DevShaderBank *b = impl_->ensure_bank(req.dev_h);
    if (!b) return P_D3D8_ERR_NOMEM;
    bs_mem_copy(nullptr, b->ps_c + req.start_reg * 4u, req.vec4_count * 16u,
                req.data, req.vec4_count * 16u);
    return P_D3D8_OK;
}

int ShaderMgr::get_ps_const(const p_d3d8_wire_const_get_req_t &req,
                            p_d3d8_wire_shader_const_t &out) noexcept {
    bs_mem::zero_obj(out);
    if (!impl_ || !devs_ || !devs_->has_device(req.dev_h)) return P_D3D8_ERR_INVALID;
    if (req.vec4_count == 0u || req.start_reg >= kMaxPsConsts ||
        req.vec4_count > kMaxPsConsts - req.start_reg) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    out.dev_h = req.dev_h;
    out.start_reg = req.start_reg;
    out.vec4_count = req.vec4_count;
    if (const DevShaderBank *b = impl_->find_bank(req.dev_h)) {
        bs_mem_copy(nullptr, out.data, req.vec4_count * 16u,
                    b->ps_c + req.start_reg * 4u, req.vec4_count * 16u);
    }
    return P_D3D8_OK;
}

int ShaderMgr::bind_vs(uint32_t dev_h, uint32_t vs_h, uint32_t do_set,
                       uint32_t &cur_out) noexcept {
    cur_out = 0u;
    if (!impl_ || !devs_ || !devs_->has_device(dev_h)) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    DevShaderBank *b = impl_->ensure_bank(dev_h);
    if (!b) return P_D3D8_ERR_NOMEM;
    if (do_set) {
        if ((vs_h & 1u) != 0u) {
            bool found = false;
            for (size_t i = 0u; i < impl_->vs_slots.size(); ++i) {
                if (impl_->vs_slots[i]->dev_h == dev_h && impl_->vs_slots[i]->handle == vs_h) found = true;
            }
            if (!found) return P_D3D8_ERR_INVALID;
        }
        b->active_vs = vs_h;
    }
    cur_out = b->active_vs;
    return P_D3D8_OK;
}

int ShaderMgr::bind_ps(uint32_t dev_h, uint32_t ps_h, uint32_t do_set,
                       uint32_t &cur_out) noexcept {
    cur_out = 0u;
    if (!impl_ || !devs_ || !devs_->has_device(dev_h)) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    DevShaderBank *b = impl_->ensure_bank(dev_h);
    if (!b) return P_D3D8_ERR_NOMEM;
    if (do_set) {
        if (ps_h != 0u) {
            bool found = false;
            for (size_t i = 0u; i < impl_->ps_slots.size(); ++i) {
                if (impl_->ps_slots[i]->dev_h == dev_h && impl_->ps_slots[i]->handle == ps_h) found = true;
            }
            if (!found) return P_D3D8_ERR_INVALID;
        }
        b->active_ps = ps_h;
    }
    cur_out = b->active_ps;
    return P_D3D8_OK;
}

int ShaderMgr::ensure_util_libs() noexcept {
    if (!impl_) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    if (impl_->util_ready) return P_D3D8_OK;
    for (uint32_t u = 0u; u < kUtilCount; ++u) {
        AirPair pair;
        int rc = kit_.compile_util_pair(static_cast<UtilShaderKind>(u), pair);
        if (rc != P_D3D8_OK) return rc;
        bs_lib_id vl = submit_air_lib(pair.vs_air);
        bs_lib_id fl = submit_air_lib(pair.fs_air);
        if (!BS_LIB_ID_IS_VALID(vl) || !BS_LIB_ID_IS_VALID(fl)) {
            release_lib(vl);
            release_lib(fl);
            return P_D3D8_ERR_INVALID;
        }
        impl_->util_libs[u] = {vl, fl};
    }
    impl_->util_ready = true;
    return P_D3D8_OK;
}

namespace {

uint64_t hash_ffp_key(const FfpKey &k) noexcept {
    const auto *bytes = reinterpret_cast<const uint8_t *>(&k);
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0u; i < sizeof(FfpKey); ++i) {
        h ^= static_cast<uint64_t>(bytes[i]);
        h *= 1099511628211ull;
    }
    return h;
}

bool ffp_key_eq(const FfpKey &a, const FfpKey &b) noexcept {
    const auto *pa = reinterpret_cast<const uint8_t *>(&a);
    const auto *pb = reinterpret_cast<const uint8_t *>(&b);
    for (size_t i = 0u; i < sizeof(FfpKey); ++i) {
        if (pa[i] != pb[i]) return false;
    }
    return true;
}

} // namespace

int ShaderMgr::ensure_ffp_pair(const FfpKey &key, LibPair &out) noexcept {
    out = {};
    if (!impl_) return P_D3D8_ERR_INVALID;
    uint64_t h = hash_ffp_key(key);
    {
        LockGuard g(&lock_);
        for (size_t i = 0u; i < impl_->ffp_cache.size(); ++i) {
            if (impl_->ffp_cache[i]->key_hash == h && ffp_key_eq(impl_->ffp_cache[i]->key, key)) {
                out = impl_->ffp_cache[i]->libs;
                return P_D3D8_OK;
            }
        }
    }
    AirPair pair;
    int rc = kit_.compile_ffp_pair(key, nullptr, pair);
    if (rc != P_D3D8_OK) return rc;
    bs_lib_id vl = submit_air_lib(pair.vs_air);
    bs_lib_id fl = submit_air_lib(pair.fs_air);
    if (!BS_LIB_ID_IS_VALID(vl) || !BS_LIB_ID_IS_VALID(fl)) {
        release_lib(vl);
        release_lib(fl);
        return P_D3D8_ERR_INVALID;
    }
    auto slot = bs_mem::make_unique<FfpCacheSlot>();
    if (!slot) {
        release_lib(vl);
        release_lib(fl);
        return P_D3D8_ERR_NOMEM;
    }
    slot->key_hash = h;
    bs_mem::copy_obj(slot->key, key);
    slot->libs = {vl, fl};
    LockGuard g(&lock_);
    impl_->ffp_cache.push_back(static_cast<bs_mem::Unique<FfpCacheSlot> &&>(slot));
    out = {vl, fl};
    return P_D3D8_OK;
}

int ShaderMgr::warm_shaders(const p_d3d8_wire_shader_warm_req_t &req,
                            p_d3d8_wire_status_rep_t &out) noexcept {
    bs_mem::zero_obj(out);
    if (!impl_ || !devs_ || !devs_->has_device(req.dev_h)) return P_D3D8_ERR_INVALID;
    if (req.warm_kind == 0u) {
        int rc = ensure_util_libs();
        out.status = rc;
        out.value = (rc == P_D3D8_OK) ? (kUtilCount * 2u) : 0u;
        return rc;
    }
    if (req.warm_kind == 1u) {
        FfpKey key{};
        key.fvf = req.fvf;
        uint32_t lc = req.light_count > kMaxLights ? kMaxLights : req.light_count;
        key.light_mask = (lc > 0u) ? ((1u << lc) - 1u) : 0u;
        key.lighting = (req.flags & 1u) != 0u ? 1u : 0u;
        key.specular_en = (req.flags & 2u) != 0u ? 1u : 0u;
        key.alpha_test_en = (req.flags & 4u) != 0u ? 1u : 0u;
        key.fog_en = (req.flags & 8u) != 0u ? 1u : 0u;
        key.point_sprite = (req.flags & 16u) != 0u ? 1u : 0u;
        key.clip_mask = (req.flags & 32u) != 0u ? 1u : 0u;
        key.normalize_n = 1u;
        key.color_vertex = 1u;
        key.alpha_func = static_cast<uint8_t>(req.alpha_func);
        key.vtx_fog_mode = static_cast<uint8_t>(req.fog_mode & 0xFu);
        key.tbl_fog_mode = static_cast<uint8_t>((req.fog_mode >> 4u) & 0xFu);
        uint32_t sc = req.stage_count > kMaxStages ? kMaxStages : req.stage_count;
        key.stage_count = static_cast<uint8_t>(sc);
        for (uint32_t s = 0u; s < sc; ++s) {
            key.stages[s].color_op = (s == 0u) ? 4u : 7u; /* MODULATE, then ADD */
            key.stages[s].color_arg1 = 2u; /* TEXTURE */
            key.stages[s].color_arg2 = 1u; /* CURRENT */
            key.stages[s].alpha_op = 2u;   /* SELECTARG1 */
            key.stages[s].alpha_arg1 = 2u;
            key.stages[s].tex_coord_idx = static_cast<uint8_t>(s);
        }
        LibPair pair{};
        int rc = ensure_ffp_pair(key, pair);
        out.status = rc;
        out.value = (rc == P_D3D8_OK) ? 2u : 0u;
        return rc;
    }
    return P_D3D8_ERR_INVALID;
}

void ShaderMgr::destroy_device_shaders(uint32_t dev_h) noexcept {
    if (!impl_) return;
    LockGuard g(&lock_);
    for (size_t i = impl_->vs_slots.size(); i > 0u; --i) {
        if (impl_->vs_slots[i - 1u]->dev_h == dev_h) {
            release_lib(impl_->vs_slots[i - 1u]->lib);
            Impl::erase_at(impl_->vs_slots, i - 1u);
        }
    }
    for (size_t i = impl_->ps_slots.size(); i > 0u; --i) {
        if (impl_->ps_slots[i - 1u]->dev_h == dev_h) {
            release_lib(impl_->ps_slots[i - 1u]->lib);
            Impl::erase_at(impl_->ps_slots, i - 1u);
        }
    }
    for (size_t i = impl_->banks.size(); i > 0u; --i) {
        if (impl_->banks[i - 1u]->dev_h == dev_h) Impl::erase_at(impl_->banks, i - 1u);
    }
}

} // namespace d3d8
