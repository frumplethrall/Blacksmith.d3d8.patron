/*
 * d3d8.patron/src/p_d3d8_shaders_resolve.cpp
 * Active shader handle lookup, FFP/custom vs_1_1/ps_1_x draw shader resolution,
 * and utility library lookup for DrawEngine.
 */
#include "p_d3d8_shaders_priv.hpp"
#include "p_d3d8_device.hpp"

namespace d3d8 {

uint32_t ShaderMgr::active_vs_handle(uint32_t dev_h) noexcept {
    if (!impl_) return 0u;
    LockGuard g(&lock_);
    const DevShaderBank *b = impl_->find_bank(dev_h);
    return b ? b->active_vs : 0u;
}

int ShaderMgr::resolve_draw_shaders(uint32_t dev_h, const FfpKey &ffp_key,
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
            if (b->active_ps != 0u) {
                for (size_t i = 0u; i < impl_->ps_slots.size(); ++i) {
                    const PsSlot *s = impl_->ps_slots[i].get();
                    if (s && s->dev_h == dev_h && s->handle == b->active_ps) {
                        custom_ps = s->lib;
                        break;
                    }
                }
            }
        }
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
