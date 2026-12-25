/*
 * d3d8.patron/src/p_d3d8_shaders_resolve.cpp
 * Active shader handle lookup, FFP/custom vs_1_1/ps_1_x draw shader resolution,
 * and utility library lookup for DrawEngine.
 */
#include "p_d3d8_shaders_priv.hpp"
#include "p_d3d8_device.hpp"

namespace d3d8 {
namespace {

bool build_ps_tail(const FfpKey &fk, const uint8_t tex_kinds[kMaxStages],
                   PsTailKey &tk, FfpKey &tail) noexcept {
    bs_mem::zero_obj(tk);
    bs_mem::zero_obj(tail);
    tk.alpha_test_en = tail.alpha_test_en = fk.alpha_test_en ? 1u : 0u;
    tk.alpha_func = tail.alpha_func = tk.alpha_test_en ? fk.alpha_func : 0u;
    tk.fog_en = tail.fog_en = fk.fog_en ? 1u : 0u;
    tk.flat_shade = tail.flat_shade = fk.flat_shade ? 1u : 0u;
    bool non_def = (tk.alpha_test_en | tk.fog_en | tk.flat_shade) != 0u;
    for (uint32_t s = 0u; s < 6u; ++s) {
        uint8_t k = tex_kinds ? tex_kinds[s] : 0u;
        if (k == P_D3D8_TEX_KIND_CUBE || k == P_D3D8_TEX_KIND_VOLUME) {
            tk.tex_kind[s] = tail.stages[s].tex_kind = k;
            non_def = true;
        }
    }
    return non_def;
}

bs_lib_id find_ps_var(const PsSlot &s, const PsTailKey &tk) noexcept {
    for (size_t i = 0u; i < s.variants.size(); ++i) {
        if (s.variants[i] && s.variants[i]->key.eq(tk)) return s.variants[i]->lib;
    }
    return {};
}

} // namespace

uint32_t ShaderMgr::active_vs_handle(uint32_t dev_h) noexcept {
    if (!impl_) return 0u;
    LockGuard g(&lock_);
    const DevShaderBank *b = impl_->find_bank(dev_h);
    return b ? b->active_vs : 0u;
}

int ShaderMgr::resolve_ps_variant(uint32_t dev_h, uint32_t ps_h, const FfpKey &ffp_key,
                                  const uint8_t tex_kinds[kMaxStages],
                                  bs_lib_id &out_lib) noexcept {
    out_lib = {};
    PsTailKey tk;
    FfpKey tail;
    bool need_var = build_ps_tail(ffp_key, tex_kinds, tk, tail);
    bs_mem::Vec<uint32_t> code;
    {
        LockGuard g(&lock_);
        PsSlot *s = impl_->find_ps_slot(dev_h, ps_h);
        if (!s) return P_D3D8_OK;
        if (!need_var || s->code.empty()) {
            out_lib = s->lib;
            return P_D3D8_OK;
        }
        out_lib = find_ps_var(*s, tk);
        if (BS_LIB_ID_IS_VALID(out_lib)) return P_D3D8_OK;
        code.resize(s->code.size());
        if (code.size() != s->code.size()) return P_D3D8_ERR_NOMEM;
        bs_mem_copy(nullptr, code.data(), code.size() * 4u, s->code.data(), code.size() * 4u);
    }
    AirModule air;
    int rc = kit_.compile_ps1x(code.data(), static_cast<uint32_t>(code.size()), tail, air);
    if (rc != P_D3D8_OK) return rc;
    bs_lib_id lid = submit_air_lib(air.air);
    if (!BS_LIB_ID_IS_VALID(lid)) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    PsSlot *s = impl_->find_ps_slot(dev_h, ps_h);
    if (!s || BS_LIB_ID_IS_VALID(out_lib = find_ps_var(*s, tk))) {
        release_lib(lid);
        return P_D3D8_OK;
    }
    auto nv = bs_mem::make_unique<PsVariant>();
    if (nv) {
        bs_mem::copy_obj(nv->key, tk);
        nv->lib = lid;
        size_t prev = s->variants.size();
        s->variants.push_back(static_cast<bs_mem::Unique<PsVariant> &&>(nv));
        if (s->variants.size() > prev) {
            out_lib = lid;
            return P_D3D8_OK;
        }
    }
    release_lib(lid);
    return P_D3D8_ERR_NOMEM;
}

int ShaderMgr::resolve_draw_shaders(uint32_t dev_h, const FfpKey &ffp_key,
                                    const uint8_t tex_kinds[kMaxStages],
                                    ResolvedShaders &out) noexcept {
    bs_mem::zero_obj(out);
    if (!impl_ || !devs_ || !devs_->has_device(dev_h)) return P_D3D8_ERR_INVALID;
    bs_lib_id custom_vs{};
    bs_lib_id custom_ps{};
    VtxDeclLayout custom_decl;
    bs_mem::zero_obj(custom_decl);
    bool has_custom_decl = false;
    {
        LockGuard g(&lock_);
        const DevShaderBank *b = impl_->find_bank(dev_h);
        if (b) {
            out.active_vs = b->active_vs;
            out.active_ps = b->active_ps;
            bs_mem_copy(nullptr, out.vs_c, sizeof(out.vs_c), b->vs_c, sizeof(out.vs_c));
            bs_mem_copy(nullptr, out.ps_c, sizeof(out.ps_c), b->ps_c, sizeof(out.ps_c));
            if ((b->active_vs & 1u) != 0u) {
                for (size_t i = 0u; i < impl_->vs_slots.size(); ++i) {
                    const VsSlot *s = impl_->vs_slots[i].get();
                    if (s && s->dev_h == dev_h && s->handle == b->active_vs) {
                        bs_mem::copy_obj(custom_decl, s->decl);
                        has_custom_decl = true;
                        if (s->has_func) custom_vs = s->lib;
                        break;
                    }
                }
            }
        }
    }
    if (out.active_ps != 0u) {
        int rc = resolve_ps_variant(dev_h, out.active_ps, ffp_key, tex_kinds, custom_ps);
        if (rc != P_D3D8_OK) return rc;
    }
    bool need_ffp = !BS_LIB_ID_IS_VALID(custom_vs) || !BS_LIB_ID_IS_VALID(custom_ps);
    LibPair ffp{};
    if (need_ffp) {
        FfpKey fk;
        bs_mem::copy_obj(fk, ffp_key);
        if (!BS_LIB_ID_IS_VALID(custom_vs) && BS_LIB_ID_IS_VALID(custom_ps)) {
            fk.ffp_flags |= kFfpFlagStandaloneVs;
        }
        int rc = ensure_ffp_pair(fk, has_custom_decl ? &custom_decl : nullptr, ffp);
        if (rc != P_D3D8_OK) return rc;
    }
    if (BS_LIB_ID_IS_VALID(custom_vs)) {
        out.vs_lib = custom_vs;
        out.vs_entry = "d3d8_vs11_main";
        out.is_custom_vs = true;
    } else {
        out.vs_lib = ffp.vs_lib;
        out.vs_entry = "d3d8_ffp_vs_main";
    }
    if (BS_LIB_ID_IS_VALID(custom_ps)) {
        out.fs_lib = custom_ps;
        out.fs_entry = "d3d8_ps1x_main";
        out.is_custom_ps = true;
    } else {
        out.fs_lib = ffp.fs_lib;
        out.fs_entry = "d3d8_ffp_fs_main";
    }
    return P_D3D8_OK;
}

int ShaderMgr::get_util_pair(UtilShaderKind kind, LibPair &out) noexcept {
    if (!impl_ || kind >= kUtilCount) return P_D3D8_ERR_INVALID;
    int rc = ensure_util_libs();
    if (rc != P_D3D8_OK) return rc;
    LockGuard g(&lock_);
    out = impl_->util_libs[kind];
    return P_D3D8_OK;
}

} // namespace d3d8
