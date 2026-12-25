/*
 * d3d8.patron/src/p_d3d8_state.cpp
 * Table-driven Direct3D 8.0/8.1 state, transform, lighting, binding, and
 * state-block manager implementation.
 */
#include "p_d3d8_state_priv.hpp"
#include "p_d3d8_device.hpp"
#include <utility>

namespace d3d8 {
namespace {

struct StateDef {
    uint16_t key;
    uint32_t val;
};

constexpr StateDef kRsDefaults[] = {
    {7u, 1u}, {8u, 3u}, {9u, 2u}, {14u, 1u}, {16u, 1u}, {19u, 2u}, {20u, 1u}, {22u, 3u},
    {23u, 4u}, {25u, 8u}, {37u, 0x3F800000u}, {38u, 0x3F800000u}, {53u, 1u}, {54u, 1u},
    {55u, 1u}, {56u, 8u}, {58u, 0xFFFFFFFFu}, {59u, 0xFFFFFFFFu}, {60u, 0xFFFFFFFFu},
    {136u, 1u}, {137u, 1u}, {141u, 1u}, {142u, 1u}, {145u, 1u}, {146u, 2u},
    {154u, 0x3F800000u}, {155u, 0x3F800000u}, {158u, 0x3F800000u}, {161u, 1u},
    {162u, 0xFFFFFFFFu}, {164u, 0x3F800000u}, {166u, 0x42800000u}, {168u, 0x0Fu},
    {171u, 1u}, {172u, 3u}, {173u, 1u},
};

constexpr StateDef kTssDefaults[] = {
    {1u, 1u}, {2u, 2u}, {3u, 1u}, {4u, 1u}, {5u, 2u}, {6u, 1u}, {13u, 1u}, {14u, 1u},
    {16u, 1u}, {17u, 1u}, {21u, 1u}, {25u, 1u}, {26u, 1u}, {27u, 1u}, {28u, 1u},
};

void init_device_state(DeviceState &st, uint32_t dev_h) noexcept {
    st.dev_h = dev_h;
    for (const StateDef &d : kRsDefaults) st.rs[d.key] = d.val;
    for (uint32_t s = 0u; s < kMaxStages; ++s) {
        for (const StateDef &d : kTssDefaults) st.tss[s][d.key] = d.val;
        st.tss[s][11u] = s;
        init_identity_mat4(st.tex_m[s]);
    }
    st.tss[0][1u] = 4u;
    st.tss[0][4u] = 2u;
    init_identity_mat4(st.view);
    init_identity_mat4(st.proj);
    for (uint32_t w = 0u; w < kWorldMax; ++w) init_identity_mat4(st.world[w]);
    st.vp.max_z = 1.0f;
}

} // namespace

void init_identity_mat4(float m[16]) noexcept {
    for (uint32_t i = 0u; i < 16u; ++i) m[i] = 0.0f;
    m[0] = 1.0f;
    m[5] = 1.0f;
    m[10] = 1.0f;
    m[15] = 1.0f;
}

void mat4_mul(const float a[16], const float b[16], float out[16]) noexcept {
    float t[16];
    for (uint32_t r = 0u; r < 4u; ++r) {
        for (uint32_t c = 0u; c < 4u; ++c) {
            t[r * 4u + c] = a[r * 4u + 0u] * b[0u + c] + a[r * 4u + 1u] * b[4u + c] +
                            a[r * 4u + 2u] * b[8u + c] + a[r * 4u + 3u] * b[12u + c];
        }
    }
    for (uint32_t i = 0u; i < 16u; ++i) out[i] = t[i];
}

DeviceState *StateMgr::Impl::find_dev(uint32_t dev_h) noexcept {
    for (size_t i = 0u; i < devs.size(); ++i) {
        if (devs[i] && devs[i]->dev_h == dev_h) return devs[i].get();
    }
    return nullptr;
}

DeviceState *StateMgr::Impl::find_or_create(uint32_t dev_h) noexcept {
    if (DeviceState *d = find_dev(dev_h)) return d;
    auto slot = bs_mem::make_unique<DeviceState>();
    if (!slot) return nullptr;
    init_device_state(*slot, dev_h);
    DeviceState *ptr = slot.get();
    devs.push_back(std::move(slot));
    return ptr;
}

StateBlock *StateMgr::Impl::find_sb(uint32_t dev_h, uint32_t token) noexcept {
    for (size_t i = 0u; i < sbs.size(); ++i) {
        if (sbs[i] && sbs[i]->dev_h == dev_h && sbs[i]->token == token) return sbs[i].get();
    }
    return nullptr;
}

StateMgr::StateMgr(const StateDeps &deps) noexcept
    : devs_(deps.devs), lock_(BS_LOCK_INIT), impl_(bs_mem::make_unique<Impl>()) {}
StateMgr::~StateMgr() noexcept = default;

namespace {

void rec_rs(StateBlock &sb, uint32_t s, uint32_t v) noexcept {
    for (size_t i = 0u; i < sb.rs.size(); ++i) {
        if (sb.rs[i].state == s) {
            sb.rs[i].val = v;
            return;
        }
    }
    sb.rs.push_back(RsRec{s, v});
}

void rec_tss(StateBlock &sb, uint32_t stg, uint32_t t, uint32_t v) noexcept {
    for (size_t i = 0u; i < sb.tss.size(); ++i) {
        if (sb.tss[i].stage == stg && sb.tss[i].type == t) {
            sb.tss[i].val = v;
            return;
        }
    }
    sb.tss.push_back(TssRec{stg, t, v});
}

} // namespace

int StateMgr::set_rs(const p_d3d8_wire_rs_req_t &req) noexcept {
    LockGuard g(&lock_);
    if (!devs_ || !devs_->has_device(req.dev_h) || req.state >= kRsMax) return P_D3D8_ERR_INVALID;
    DeviceState *st = impl_->find_or_create(req.dev_h);
    if (!st) return P_D3D8_ERR_NOMEM;
    if (st->recording_sb != 0u) {
        if (StateBlock *sb = impl_->find_sb(req.dev_h, st->recording_sb)) rec_rs(*sb, req.state, req.value);
        return P_D3D8_OK;
    }
    st->rs[req.state] = req.value;
    return P_D3D8_OK;
}

int StateMgr::get_rs(const p_d3d8_wire_rs_req_t &req, uint32_t &out_val) noexcept {
    LockGuard g(&lock_);
    if (!devs_ || !devs_->has_device(req.dev_h) || req.state >= kRsMax) return P_D3D8_ERR_INVALID;
    DeviceState *st = impl_->find_or_create(req.dev_h);
    if (!st) return P_D3D8_ERR_NOMEM;
    out_val = st->rs[req.state];
    return P_D3D8_OK;
}

int StateMgr::set_tss(const p_d3d8_wire_tss_req_t &req) noexcept {
    LockGuard g(&lock_);
    if (!devs_ || !devs_->has_device(req.dev_h) || req.stage >= kMaxStages || req.type >= kTssMax)
        return P_D3D8_ERR_INVALID;
    DeviceState *st = impl_->find_or_create(req.dev_h);
    if (!st) return P_D3D8_ERR_NOMEM;
    if (st->recording_sb != 0u) {
        if (StateBlock *sb = impl_->find_sb(req.dev_h, st->recording_sb))
            rec_tss(*sb, req.stage, req.type, req.value);
        return P_D3D8_OK;
    }
    st->tss[req.stage][req.type] = req.value;
    return P_D3D8_OK;
}

int StateMgr::get_tss(const p_d3d8_wire_tss_req_t &req, uint32_t &out_val) noexcept {
    LockGuard g(&lock_);
    if (!devs_ || !devs_->has_device(req.dev_h) || req.stage >= kMaxStages || req.type >= kTssMax)
        return P_D3D8_ERR_INVALID;
    DeviceState *st = impl_->find_or_create(req.dev_h);
    if (!st) return P_D3D8_ERR_NOMEM;
    out_val = st->tss[req.stage][req.type];
    return P_D3D8_OK;
}

} // namespace d3d8
