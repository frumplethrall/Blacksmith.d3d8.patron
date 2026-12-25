/*
 * d3d8.patron/src/p_d3d8_device.cpp
 * Metal 4 Device & SwapChain lifecycle over Blacksmith Forge doorways.
 */
#include "p_d3d8_device.hpp"
#include "p_d3d8_formats.hpp"

#include "bs_bellows_mem_cpp.hpp"

namespace d3d8 {
namespace {

void init_identity_gamma(p_d3d8_wire_gamma_t &g) noexcept {
    bs_mem::zero_obj(g);
    for (uint32_t i = 0u; i < 256u; ++i) {
        uint16_t v = static_cast<uint16_t>(i * 257u);
        g.red[i] = v;
        g.green[i] = v;
        g.blue[i] = v;
    }
}

int fail_rep(p_d3d8_wire_dev_rep_t &out, int rc) noexcept {
    out.status = rc;
    return rc;
}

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
    : deps_(deps), lock_(BS_LOCK_INIT), next_handle_(1u), destroy_hook_(nullptr),
      destroy_ctx_(nullptr), devs_{}, scs_{} {}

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

int DeviceMgr::alloc_sc_targets(SwapChainSlot &sc) noexcept {
    const FormatDesc *bb_fmt = find_format(sc.pp.bb_format);
    if (!bb_fmt) return P_D3D8_ERR_NOTAVAIL;
    ForgeTexGuard new_bb{};
    ForgeTexGuard new_ds{};
    if (deps_.res_svc && deps_.res_svc->vt && deps_.res_svc->vt->create_tex) {
        bs_core_texture_desc_t bd{};
        bd.width = sc.pp.bb_width;
        bd.height = sc.pp.bb_height;
        bd.pixel_format = bb_fmt->mtl_fmt;
        bd.mip_levels = 1u;
        bd.sample_count = 1u;
        bd.usage_flags = 0x3u;
        new_bb = ForgeTexGuard(deps_.res_svc, deps_.sync_svc,
                               deps_.res_svc->vt->create_tex(deps_.res_svc->res, &bd));
        if (!new_bb.valid()) return P_D3D8_ERR_NOMEM;
        if (sc.pp.auto_ds != 0u) {
            const FormatDesc *ds_fmt = find_format(sc.pp.auto_ds_fmt);
            bs_core_texture_desc_t dd = bd;
            dd.pixel_format = ds_fmt->mtl_fmt;
            dd.usage_flags = 0x2u;
            new_ds = ForgeTexGuard(deps_.res_svc, deps_.sync_svc,
                                   deps_.res_svc->vt->create_tex(deps_.res_svc->res, &dd));
            if (!new_ds.valid()) return P_D3D8_ERR_NOMEM;
        }
    }
    sc.bb_tex = static_cast<ForgeTexGuard &&>(new_bb);
    sc.ds_tex = static_cast<ForgeTexGuard &&>(new_ds);
    sc.bb_h = next_handle_++;
    sc.ds_h = sc.pp.auto_ds ? next_handle_++ : 0u;
    if (sc.is_implicit && deps_.disp_svc && deps_.disp_svc->vt && deps_.disp_svc->vt->resize_layer) {
        deps_.disp_svc->vt->resize_layer(deps_.disp_svc->display, sc.pp.bb_width, sc.pp.bb_height);
    }
    return P_D3D8_OK;
}

int DeviceMgr::create_device(const p_d3d8_wire_dev_create_req_t &req,
                             p_d3d8_wire_dev_rep_t &out) noexcept {
    bs_mem::zero_obj(out);
    p_d3d8_wire_pp_t pp = req.pp;
    int rc = (req.adapter == 0u) ? resolve_pp(pp) : P_D3D8_ERR_INVALID;
    if (rc != P_D3D8_OK) return fail_rep(out, rc);
    LockGuard guard(&lock_);
    DeviceSlot *dev = nullptr;
    SwapChainSlot *sc = nullptr;
    for (auto &d : devs_) {
        if (!d.active && !dev) dev = &d;
    }
    for (auto &s : scs_) {
        if (!s.active && !sc) sc = &s;
    }
    if (!dev || !sc) return fail_rep(out, P_D3D8_ERR_NOMEM);
    sc->pp = pp;
    sc->is_implicit = true;
    rc = alloc_sc_targets(*sc);
    if (rc != P_D3D8_OK) return fail_rep(out, rc);
    dev->active = true;
    dev->handle = next_handle_++;
    dev->sdk_version = req.sdk_version;
    dev->behavior_flags = req.behavior_flags;
    dev->default_live = 0u;
    dev->frame_n = 0ull;
    sc->active = true;
    sc->handle = next_handle_++;
    sc->dev_h = dev->handle;
    dev->implicit_sc_h = sc->handle;
    dev->active_rt_h = sc->bb_h;
    dev->active_ds_h = sc->ds_h;
    init_identity_gamma(sc->gamma);
    dev->active_rt_h = sc->bb_h;
    dev->active_ds_h = sc->ds_h;
    out = {P_D3D8_OK, dev->handle, sc->handle, sc->bb_h, sc->ds_h, 0u, sc->pp};
    return P_D3D8_OK;
}

int DeviceMgr::destroy_device(uint32_t dev_h) noexcept {
    DestroyHookFn hook = nullptr;
    void *hook_ctx = nullptr;
    {
        LockGuard guard(&lock_);
        if (!find_dev(dev_h)) return P_D3D8_ERR_INVALID;
        hook = destroy_hook_;
        hook_ctx = destroy_ctx_;
    }
    if (hook) hook(hook_ctx, dev_h);
    LockGuard guard(&lock_);
    DeviceSlot *dev = find_dev(dev_h);
    if (!dev) return P_D3D8_ERR_INVALID;
    if (deps_.sync_svc && deps_.sync_svc->vt && deps_.sync_svc->vt->wait_idle) {
        deps_.sync_svc->vt->wait_idle(deps_.sync_svc->sync, 2000u);
    }
    for (auto &sc : scs_) {
        if (sc.active && sc.dev_h == dev_h) {
            sc.bb_tex.reset();
            sc.ds_tex.reset();
            sc.active = false;
        }
    }
    dev->active = false;
    return P_D3D8_OK;
}

int DeviceMgr::reset_device(const p_d3d8_wire_dev_reset_req_t &req,
                            p_d3d8_wire_dev_rep_t &out) noexcept {
    bs_mem::zero_obj(out);
    DestroyHookFn flush_fn = nullptr;
    void *flush_ctx = nullptr;
    {
        LockGuard guard(&lock_);
        flush_fn = flush_hook_;
        flush_ctx = flush_ctx_;
    }
    if (flush_fn) flush_fn(flush_ctx, req.dev_h);
    p_d3d8_wire_pp_t pp = req.pp;
    int rc = resolve_pp(pp);
    if (rc != P_D3D8_OK) return fail_rep(out, rc);
    DestroyHookFn reset_fn = nullptr;
    void *reset_ctx = nullptr;
    {
        LockGuard guard(&lock_);
        DeviceSlot *dev = find_dev(req.dev_h);
        SwapChainSlot *sc = find_sc(req.dev_h, 0u);
        if (!dev || !sc || dev->default_live != 0u) return fail_rep(out, P_D3D8_ERR_INVALID);
        for (const auto &other : scs_) {
            if (other.active && other.dev_h == req.dev_h && !other.is_implicit) {
                return fail_rep(out, P_D3D8_ERR_INVALID);
            }
        }
        if (deps_.sync_svc && deps_.sync_svc->vt && deps_.sync_svc->vt->wait_idle) {
            deps_.sync_svc->vt->wait_idle(deps_.sync_svc->sync, 2000u);
        }
        p_d3d8_wire_pp_t saved_pp = sc->pp;
        sc->pp = pp;
        rc = alloc_sc_targets(*sc);
        if (rc != P_D3D8_OK) {
            sc->pp = saved_pp;
            return fail_rep(out, rc);
        }
        dev->active_rt_h = sc->bb_h;
        dev->active_ds_h = sc->ds_h;
        reset_fn = reset_hook_;
        reset_ctx = reset_ctx_;
        out = {P_D3D8_OK, dev->handle, sc->handle, sc->bb_h, sc->ds_h, 0u, sc->pp};
    }
    if (reset_fn) reset_fn(reset_ctx, req.dev_h);
    return P_D3D8_OK;
}

int DeviceMgr::present(const p_d3d8_wire_present_req_t &req) noexcept {
    DestroyHookFn flush_fn = nullptr;
    void *flush_ctx = nullptr;
    {
        LockGuard guard(&lock_);
        flush_fn = flush_hook_;
        flush_ctx = flush_ctx_;
    }
    if (flush_fn) flush_fn(flush_ctx, req.dev_h);
    LockGuard guard(&lock_);
    DeviceSlot *dev = find_dev(req.dev_h);
    SwapChainSlot *sc = find_sc(req.dev_h, req.sc_h);
    if (!dev || !sc) return P_D3D8_ERR_INVALID;
    uint64_t seq = next_commit_seq();
    dev->frame_n = seq;
    if (sc->bb_tex.valid() && deps_.disp_svc && deps_.disp_svc->vt &&
        deps_.disp_svc->vt->present_copy) {
        struct bs_core_cmd_enc *ce = (deps_.frame_svc && deps_.frame_svc->cmd &&
                                      deps_.frame_svc->vt && deps_.frame_svc->vt->enc_primary)
                                         ? deps_.frame_svc->vt->enc_primary(deps_.frame_svc->cmd)
                                         : nullptr;
        deps_.disp_svc->vt->present_copy(deps_.disp_svc->display, ce, sc->bb_tex.id(), seq);
        if (deps_.disp_svc->vt->commit_encoders) {
            if (ce) {
                deps_.disp_svc->vt->commit_encoders(deps_.disp_svc->display, &ce, 1u, seq);
            } else {
                deps_.disp_svc->vt->commit_encoders(deps_.disp_svc->display, nullptr, 0u, seq);
            }
        }
    }
    return P_D3D8_OK;
}

int DeviceMgr::create_swapchain(const p_d3d8_wire_dev_reset_req_t &req,
                                p_d3d8_wire_dev_rep_t &out) noexcept {
    bs_mem::zero_obj(out);
    p_d3d8_wire_pp_t pp = req.pp;
    int rc = resolve_pp(pp);
    if (rc != P_D3D8_OK) return fail_rep(out, rc);
    LockGuard guard(&lock_);
    if (!find_dev(req.dev_h)) return fail_rep(out, P_D3D8_ERR_INVALID);
    SwapChainSlot *sc = nullptr;
    for (auto &s : scs_) {
        if (!s.active && !sc) sc = &s;
    }
    if (!sc) return fail_rep(out, P_D3D8_ERR_NOMEM);
    sc->pp = pp;
    sc->is_implicit = false;
    rc = alloc_sc_targets(*sc);
    if (rc != P_D3D8_OK) return fail_rep(out, rc);
    sc->active = true;
    sc->handle = next_handle_++;
    sc->dev_h = req.dev_h;
    init_identity_gamma(sc->gamma);
    out = {P_D3D8_OK, req.dev_h, sc->handle, sc->bb_h, sc->ds_h, 0u, sc->pp};
    return P_D3D8_OK;
}

int DeviceMgr::destroy_swapchain(uint32_t dev_h, uint32_t sc_h) noexcept {
    LockGuard guard(&lock_);
    SwapChainSlot *sc = find_sc(dev_h, sc_h);
    if (!sc || sc->is_implicit) return P_D3D8_ERR_INVALID;
    if (deps_.sync_svc && deps_.sync_svc->vt && deps_.sync_svc->vt->wait_idle) {
        deps_.sync_svc->vt->wait_idle(deps_.sync_svc->sync, 2000u);
    }
    sc->bb_tex.reset();
    sc->ds_tex.reset();
    sc->active = false;
    return P_D3D8_OK;
}

int DeviceMgr::set_gamma(const p_d3d8_wire_gamma_t &req) noexcept {
    LockGuard guard(&lock_);
    SwapChainSlot *sc = find_sc(req.dev_h, req.sc_h);
    if (!sc) return P_D3D8_ERR_INVALID;
    bs_mem::copy_obj(sc->gamma, req);
    return P_D3D8_OK;
}

int DeviceMgr::get_gamma(uint32_t dev_h, uint32_t sc_h,
                         p_d3d8_wire_gamma_t &out) noexcept {
    LockGuard guard(&lock_);
    SwapChainSlot *sc = find_sc(dev_h, sc_h);
    if (!sc) return P_D3D8_ERR_INVALID;
    bs_mem::copy_obj(out, sc->gamma);
    return P_D3D8_OK;
}

void DeviceMgr::add_default_pool_ref(uint32_t dev_h, int32_t delta) noexcept {
    LockGuard guard(&lock_);
    DeviceSlot *dev = find_dev(dev_h);
    if (!dev) return;
    if (delta > 0) {
        dev->default_live += static_cast<uint32_t>(delta);
    } else if (delta < 0) {
        uint32_t sub = static_cast<uint32_t>(-delta);
        dev->default_live = (dev->default_live > sub) ? (dev->default_live - sub) : 0u;
    }
}

void DeviceMgr::set_destroy_hook(DestroyHookFn fn, void *ctx) noexcept {
    LockGuard guard(&lock_);
    destroy_hook_ = fn;
    destroy_ctx_ = ctx;
}

void DeviceMgr::set_pre_present_hook(DestroyHookFn fn, void *ctx) noexcept {
    LockGuard guard(&lock_);
    flush_hook_ = fn;
    flush_ctx_ = ctx;
}

void DeviceMgr::set_reset_hook(DestroyHookFn fn, void *ctx) noexcept {
    LockGuard guard(&lock_);
    reset_hook_ = fn;
    reset_ctx_ = ctx;
}

bool DeviceMgr::has_device(uint32_t dev_h) noexcept {
    LockGuard guard(&lock_);
    return find_dev(dev_h) != nullptr;
}

bool DeviceMgr::get_implicit_targets(uint32_t dev_h, bs_tex_id &out_bb, bs_tex_id &out_ds,
                                     p_d3d8_wire_pp_t &out_pp) noexcept {
    LockGuard guard(&lock_);
    SwapChainSlot *sc = find_sc(dev_h, 0u);
    if (!sc) return false;
    out_bb = sc->bb_tex.id();
    out_ds = sc->ds_tex.id();
    out_pp = sc->pp;
    return true;
}

int DeviceMgr::set_active_targets(uint32_t dev_h, uint32_t rt_h, uint32_t ds_h,
                                  uint32_t flags) noexcept {
    DestroyHookFn flush_fn = nullptr;
    void *flush_ctx = nullptr;
    {
        LockGuard guard(&lock_);
        flush_fn = flush_hook_;
        flush_ctx = flush_ctx_;
    }
    if (flush_fn) flush_fn(flush_ctx, dev_h);
    LockGuard guard(&lock_);
    DeviceSlot *dev = find_dev(dev_h);
    SwapChainSlot *sc = find_sc(dev_h, 0u);
    if (!dev || !sc) return P_D3D8_ERR_INVALID;
    if ((flags & 1u) != 0u) dev->active_rt_h = (rt_h != 0u) ? rt_h : sc->bb_h;
    if ((flags & 2u) != 0u) dev->active_ds_h = ds_h;
    return P_D3D8_OK;
}

bool DeviceMgr::get_active_targets(uint32_t dev_h, uint32_t &out_rt, uint32_t &out_ds) noexcept {
    LockGuard guard(&lock_);
    DeviceSlot *dev = find_dev(dev_h);
    if (!dev) return false;
    out_rt = dev->active_rt_h;
    out_ds = dev->active_ds_h;
    return true;
}

uint64_t DeviceMgr::next_commit_seq() noexcept {
    return __atomic_add_fetch(&commit_seq_, 1ull, __ATOMIC_RELAXED);
}

} // namespace d3d8
