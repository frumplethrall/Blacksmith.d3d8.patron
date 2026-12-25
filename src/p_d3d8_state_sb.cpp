/*
 * d3d8.patron/src/p_d3d8_state_sb.cpp
 * Table-driven Direct3D 8.0/8.1 State Block recorder, CreateStateBlock,
 * ApplyStateBlock, CaptureStateBlock, and device state cleanup.
 */
#include "p_d3d8_state_priv.hpp"
#include "p_d3d8_device.hpp"
#include <utility>

namespace d3d8 {
namespace {

constexpr uint16_t kPixelRs[] = {
    7u, 8u, 9u, 10u, 14u, 15u, 16u, 19u, 20u, 23u, 24u, 25u, 26u, 27u, 28u, 29u,
    34u, 35u, 36u, 37u, 38u, 40u, 47u, 52u, 53u, 54u, 55u, 56u, 57u, 58u, 59u, 60u,
    128u, 129u, 130u, 131u, 132u, 133u, 134u, 135u, 168u, 171u,
};
constexpr uint16_t kVertexRs[] = {
    22u, 28u, 29u, 35u, 36u, 37u, 38u, 48u, 136u, 137u, 139u, 140u, 141u, 142u, 143u,
    145u, 146u, 147u, 148u, 151u, 152u, 154u, 155u, 156u, 157u, 158u, 159u, 160u,
    161u, 162u, 163u, 164u, 166u, 167u, 170u, 172u, 173u,
};
constexpr uint8_t kPixelTss[] = {
    1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 13u, 14u, 15u, 16u, 17u, 18u,
    19u, 20u, 21u, 22u, 23u, 25u, 26u, 27u, 28u,
};
constexpr uint8_t kVertexTss[] = {11u, 24u};

float *sb_xform_ptr(DeviceState &st, uint32_t type) noexcept {
    if (type == 2u) return st.view;
    if (type == 3u) return st.proj;
    if (type >= 16u && type < 24u) return st.tex_m[type - 16u];
    if (type >= 256u && type < 256u + kWorldMax) return st.world[type - 256u];
    return nullptr;
}

void push_xform_snap(StateBlock &sb, uint32_t type, const float m[16]) noexcept {
    auto rec = bs_mem::make_unique<XformRec>();
    if (!rec) return;
    rec->type = type;
    for (uint32_t i = 0u; i < 16u; ++i) rec->m[i] = m[i];
    sb.xforms.push_back(std::move(rec));
}

void populate_sb(StateBlock &sb, const DeviceState &st, uint32_t sbt) noexcept {
    if (sbt == 1u || sbt == 2u) {
        for (uint16_t k : kPixelRs) sb.rs.push_back(RsRec{k, st.rs[k]});
        for (uint32_t s = 0u; s < kMaxStages; ++s)
            for (uint8_t t : kPixelTss) sb.tss.push_back(TssRec{s, t, st.tss[s][t]});
    }
    if (sbt == 1u || sbt == 3u) {
        for (uint16_t k : kVertexRs) sb.rs.push_back(RsRec{k, st.rs[k]});
        for (uint32_t s = 0u; s < kMaxStages; ++s)
            for (uint8_t t : kVertexTss) sb.tss.push_back(TssRec{s, t, st.tss[s][t]});
        sb.has_mat = 1u;
        bs_mem::copy_obj(sb.mat, st.mat);
        for (size_t i = 0u; i < st.lights.size(); ++i) {
            if (!st.lights[i]) continue;
            auto ls = bs_mem::make_unique<LightSlot>();
            if (!ls) continue;
            bs_mem::copy_obj(*ls, *st.lights[i]);
            sb.lights.push_back(std::move(ls));
        }
    }
    if (sbt == 1u) {
        sb.has_vp = 1u;
        bs_mem::copy_obj(sb.vp, st.vp);
        sb.has_ib = 1u;
        sb.ib_h = st.ib_h;
        sb.base_vtx = st.base_vtx;
        sb.clip_mask = 0x3Fu;
        sb.tex_mask = 0xFFu;
        sb.vb_mask = 0xFFu;
        for (uint32_t p = 0u; p < kClipMax; ++p)
            for (uint32_t k = 0u; k < 4u; ++k) sb.clip_planes[p][k] = st.clip_planes[p][k];
        for (uint32_t s = 0u; s < kMaxStages; ++s) {
            sb.tex_h[s] = st.tex_h[s];
            sb.vb_h[s] = st.vb_h[s];
            sb.vb_stride[s] = st.vb_stride[s];
            push_xform_snap(sb, 16u + s, st.tex_m[s]);
        }
        push_xform_snap(sb, 2u, st.view);
        push_xform_snap(sb, 3u, st.proj);
        push_xform_snap(sb, 256u, st.world[0]);
    }
}

void apply_sb(const StateBlock &sb, DeviceState &st) noexcept {
    for (size_t i = 0u; i < sb.rs.size(); ++i) st.rs[sb.rs[i].state] = sb.rs[i].val;
    for (size_t i = 0u; i < sb.tss.size(); ++i) st.tss[sb.tss[i].stage][sb.tss[i].type] = sb.tss[i].val;
    for (size_t i = 0u; i < sb.xforms.size(); ++i) {
        if (sb.xforms[i]) {
            if (float *d = sb_xform_ptr(st, sb.xforms[i]->type))
                for (uint32_t k = 0u; k < 16u; ++k) d[k] = sb.xforms[i]->m[k];
        }
    }
    if (sb.has_vp) {
        st.vp_set = 1u;
        bs_mem::copy_obj(st.vp, sb.vp);
    }
    if (sb.has_mat) bs_mem::copy_obj(st.mat, sb.mat);
    if (sb.has_ib) {
        st.ib_h = sb.ib_h;
        st.base_vtx = sb.base_vtx;
    }
    for (uint32_t p = 0u; p < kClipMax; ++p) {
        if ((sb.clip_mask & (1u << p)) != 0u)
            for (uint32_t k = 0u; k < 4u; ++k) st.clip_planes[p][k] = sb.clip_planes[p][k];
    }
    for (uint32_t s = 0u; s < kMaxStages; ++s) {
        if ((sb.tex_mask & (1u << s)) != 0u) st.tex_h[s] = sb.tex_h[s];
        if ((sb.vb_mask & (1u << s)) != 0u) {
            st.vb_h[s] = sb.vb_h[s];
            st.vb_stride[s] = sb.vb_stride[s];
        }
    }
    for (size_t i = 0u; i < sb.lights.size(); ++i) {
        if (!sb.lights[i]) continue;
        LightSlot *dst = nullptr;
        for (size_t j = 0u; j < st.lights.size(); ++j)
            if (st.lights[j] && st.lights[j]->index == sb.lights[i]->index) dst = st.lights[j].get();
        if (!dst) {
            auto ns = bs_mem::make_unique<LightSlot>();
            if (!ns) continue;
            ns->index = sb.lights[i]->index;
            dst = ns.get();
            st.lights.push_back(std::move(ns));
        }
        if (sb.lights[i]->defined) {
            bs_mem::copy_obj(dst->desc, sb.lights[i]->desc);
            dst->defined = 1u;
        }
        dst->enabled = sb.lights[i]->enabled;
    }
}

void capture_sb(StateBlock &sb, const DeviceState &st) noexcept {
    for (size_t i = 0u; i < sb.rs.size(); ++i) sb.rs[i].val = st.rs[sb.rs[i].state];
    for (size_t i = 0u; i < sb.tss.size(); ++i) sb.tss[i].val = st.tss[sb.tss[i].stage][sb.tss[i].type];
    for (size_t i = 0u; i < sb.xforms.size(); ++i) {
        if (sb.xforms[i]) {
            const float *s = sb_xform_ptr(const_cast<DeviceState &>(st), sb.xforms[i]->type);
            if (s) for (uint32_t k = 0u; k < 16u; ++k) sb.xforms[i]->m[k] = s[k];
        }
    }
    if (sb.has_vp) bs_mem::copy_obj(sb.vp, st.vp);
    if (sb.has_mat) bs_mem::copy_obj(sb.mat, st.mat);
    if (sb.has_ib) {
        sb.ib_h = st.ib_h;
        sb.base_vtx = st.base_vtx;
    }
    for (uint32_t p = 0u; p < kClipMax; ++p)
        if ((sb.clip_mask & (1u << p)) != 0u)
            for (uint32_t k = 0u; k < 4u; ++k) sb.clip_planes[p][k] = st.clip_planes[p][k];
    for (uint32_t s = 0u; s < kMaxStages; ++s) {
        if ((sb.tex_mask & (1u << s)) != 0u) sb.tex_h[s] = st.tex_h[s];
        if ((sb.vb_mask & (1u << s)) != 0u) {
            sb.vb_h[s] = st.vb_h[s];
            sb.vb_stride[s] = st.vb_stride[s];
        }
    }
}

} // namespace

int StateMgr::state_block_cmd(const p_d3d8_wire_rs_req_t &req, uint32_t &out_val) noexcept {
    LockGuard g(&lock_);
    if (!devs_ || !devs_->has_device(req.dev_h)) return P_D3D8_ERR_INVALID;
    DeviceState *st = impl_->find_or_create(req.dev_h);
    if (!st) return P_D3D8_ERR_NOMEM;
    switch (req.state) {
    case 0u: {
        if (st->recording_sb != 0u) return P_D3D8_ERR_INVALID;
        auto sb = bs_mem::make_unique<StateBlock>();
        if (!sb) return P_D3D8_ERR_NOMEM;
        sb->token = impl_->next_sb++;
        sb->dev_h = req.dev_h;
        st->recording_sb = sb->token;
        out_val = sb->token;
        impl_->sbs.push_back(std::move(sb));
        return P_D3D8_OK;
    }
    case 1u:
        if (st->recording_sb == 0u) return P_D3D8_ERR_INVALID;
        out_val = st->recording_sb;
        st->recording_sb = 0u;
        return P_D3D8_OK;
    case 2u: {
        if (req.value < 1u || req.value > 3u || st->recording_sb != 0u) return P_D3D8_ERR_INVALID;
        auto sb = bs_mem::make_unique<StateBlock>();
        if (!sb) return P_D3D8_ERR_NOMEM;
        sb->token = impl_->next_sb++;
        sb->dev_h = req.dev_h;
        populate_sb(*sb, *st, req.value);
        out_val = sb->token;
        impl_->sbs.push_back(std::move(sb));
        return P_D3D8_OK;
    }
    case 3u: {
        StateBlock *sb = impl_->find_sb(req.dev_h, req.value);
        if (!sb || st->recording_sb != 0u) return P_D3D8_ERR_INVALID;
        apply_sb(*sb, *st);
        return P_D3D8_OK;
    }
    case 4u: {
        StateBlock *sb = impl_->find_sb(req.dev_h, req.value);
        if (!sb || st->recording_sb != 0u) return P_D3D8_ERR_INVALID;
        capture_sb(*sb, *st);
        return P_D3D8_OK;
    }
    case 5u:
        if (st->recording_sb == req.value) return P_D3D8_ERR_INVALID;
        for (size_t i = 0u; i < impl_->sbs.size(); ++i) {
            if (impl_->sbs[i] && impl_->sbs[i]->dev_h == req.dev_h && impl_->sbs[i]->token == req.value) {
                impl_->sbs[i].reset();
                return P_D3D8_OK;
            }
        }
        return P_D3D8_ERR_INVALID;
    default:
        return P_D3D8_ERR_INVALID;
    }
}

int StateMgr::validate_device(uint32_t dev_h, uint32_t &passes_out) noexcept {
    LockGuard g(&lock_);
    if (!devs_ || !devs_->has_device(dev_h)) return P_D3D8_ERR_INVALID;
    passes_out = 1u;
    return P_D3D8_OK;
}

void StateMgr::get_bound_textures(uint32_t dev_h, uint32_t out_tex[kMaxStages]) noexcept {
    LockGuard g(&lock_);
    const DeviceState *st = impl_->find_dev(dev_h);
    for (uint32_t s = 0u; s < kMaxStages; ++s) out_tex[s] = st ? st->tex_h[s] : 0u;
}

void StateMgr::destroy_device_state(uint32_t dev_h) noexcept {
    LockGuard g(&lock_);
    for (size_t i = 0u; i < impl_->sbs.size(); ++i) {
        if (impl_->sbs[i] && impl_->sbs[i]->dev_h == dev_h) impl_->sbs[i].reset();
    }
    for (size_t i = 0u; i < impl_->devs.size(); ++i) {
        if (impl_->devs[i] && impl_->devs[i]->dev_h == dev_h) impl_->devs[i].reset();
    }
}

} // namespace d3d8
