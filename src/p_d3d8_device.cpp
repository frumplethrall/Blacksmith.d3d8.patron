/*
 * d3d8.patron/src/p_d3d8_device.cpp
 * Metal 4 Device & SwapChain lifecycle over Blacksmith Forge doorways.
 */
#include "p_d3d8_device.hpp"
#include "p_d3d8_formats.hpp"

#include "bs_bellows_mem_cpp.hpp"

namespace d3d8 {
namespace {

uint64_t next_retire_serial(const bs_forge_sync_service_v1_t *sync) noexcept {
    if (sync && sync->vt && sync->vt->submitted_serial) {
        return sync->vt->submitted_serial(sync->sync);
    }
    return 0ull;
}

} // namespace

ForgeTexGuard::ForgeTexGuard(ForgeTexGuard &&o) noexcept
    : res_(o.res_), sync_(o.sync_), id_(o.id_) { o.id_ = bs_tex_id{}; }

ForgeTexGuard &ForgeTexGuard::operator=(ForgeTexGuard &&o) noexcept {
    if (this != &o) {
        reset();
        res_ = o.res_;
        sync_ = o.sync_;
        id_ = o.id_;
        o.id_ = bs_tex_id{};
    }
    return *this;
}

void ForgeTexGuard::reset() noexcept {
    if (BS_TEX_ID_IS_VALID(id_) && res_ && res_->vt && res_->vt->destroy_tex) {
        res_->vt->destroy_tex(res_->res, id_, next_retire_serial(sync_));
    }
    id_ = bs_tex_id{};
}

DeviceMgr::DeviceMgr(const DeviceDeps &deps) noexcept
    : deps_(deps), lock_(BS_LOCK_INIT), next_handle_(1u), devs_{}, scs_{} {}

DeviceMgr::~DeviceMgr() noexcept {
    LockGuard guard(&lock_);
    if (deps_.sync_svc && deps_.sync_svc->vt && deps_.sync_svc->vt->wait_idle) {
        deps_.sync_svc->vt->wait_idle(deps_.sync_svc->sync, 2000u);
    }
    for (auto &sc : scs_) {
        sc.bb_tex.reset();
        sc.ds_tex.reset();
        sc.active = false;
    }
}

DeviceMgr::DeviceSlot *DeviceMgr::find_dev(uint32_t dev_h) noexcept {
    if (dev_h == 0u) return nullptr;
    for (auto &d : devs_) {
        if (d.active && d.handle == dev_h) return &d;
    }
    return nullptr;
}

DeviceMgr::SwapChainSlot *DeviceMgr::find_sc(uint32_t dev_h, uint32_t sc_h) noexcept {
    if (dev_h == 0u) return nullptr;
    for (auto &sc : scs_) {
        if (!sc.active || sc.dev_h != dev_h) continue;
        if (sc_h == 0u ? sc.is_implicit : (sc.handle == sc_h)) return &sc;
    }
    return nullptr;
}

int DeviceMgr::resolve_pp(p_d3d8_wire_pp_t &pp) const noexcept {
    bs_display_metrics_t m{};
    if (deps_.caps) {
        m = deps_.caps->query_metrics();
    } else {
        m.display_w = m.window_w = 1920u;
        m.display_h = m.window_h = 1080u;
        m.refresh_hz = 60u;
    }
    if (pp.bb_width == 0u) pp.bb_width = pp.windowed ? m.window_w : m.display_w;
    if (pp.bb_height == 0u) pp.bb_height = pp.windowed ? m.window_h : m.display_h;
    if (pp.bb_format == P_D3D8_FMT_UNKNOWN) {
        if (!pp.windowed) return P_D3D8_ERR_INVALID;
        pp.bb_format = P_D3D8_FMT_X8R8G8B8;
    }
    if (pp.bb_count == 0u) pp.bb_count = 1u;
    if (pp.bb_count > 3u) return P_D3D8_ERR_INVALID;
    if (pp.msaa_type != 0u && pp.msaa_type != 2u && pp.msaa_type != 4u) return P_D3D8_ERR_NOTAVAIL;
    const FormatDesc *bb = find_format(pp.bb_format);
    if (!bb || (bb->flags & kFmtRt) == 0u) return P_D3D8_ERR_NOTAVAIL;
    if (pp.auto_ds != 0u) {
        const FormatDesc *ds = find_format(pp.auto_ds_fmt);
        if (!ds || (ds->flags & kFmtDepth) == 0u) return P_D3D8_ERR_NOTAVAIL;
    }
    return P_D3D8_OK;
}

} // namespace d3d8
