/*
 * d3d8.patron/src/p_d3d8_resources.cpp
 * Metal 4 opaque Resource & Pool manager (DEFAULT / MANAGED / SYSTEMMEM) for
 * Direct3D 8 buffers, 2D/Cube/Volume textures, surfaces, copies, and palettes.
 */
#include "p_d3d8_resources.hpp"
#include "p_d3d8_convert.hpp"
#include "p_d3d8_formats.hpp"

namespace d3d8 {
namespace {

uint64_t next_retire(const bs_forge_sync_service_v1_t *sync) noexcept {
    if (sync && sync->vt && sync->vt->submitted_serial) {
        return sync->vt->submitted_serial(sync->sync);
    }
    return 0ull;
}

} // namespace

struct ResourceMgr::BufEntry {
    uint32_t             handle, dev_h, byte_size, usage, fvf, format, pool, is_index;
    ForgeBufGuard        gpu;
    bs_mem::Vec<uint8_t> shadow;
};

struct ResourceMgr::TexEntry {
    uint32_t             handle, dev_h, kind, width, height, depth, levels;
    uint32_t             usage, format, pool, lockable;
    ForgeTexGuard        gpu;
    bs_mem::Vec<uint8_t> shadow; /* Slice-0 / mip-0 CPU backing for SYSTEMMEM/MANAGED */
};

struct ResourceMgr::PalBank {
    uint32_t dev_h;
    uint32_t current_idx;
    struct Slot {
        bool     valid;
        uint32_t entries[256];
    };
    bs_mem::Vec<Slot> slots;
};

ForgeBufGuard::ForgeBufGuard(ForgeBufGuard &&o) noexcept
    : res_(o.res_), sync_(o.sync_), id_(o.id_) { o.id_ = bs_buf_id{}; }

ForgeBufGuard &ForgeBufGuard::operator=(ForgeBufGuard &&o) noexcept {
    if (this != &o) {
        reset();
        res_ = o.res_;
        sync_ = o.sync_;
        id_ = o.id_;
        o.id_ = bs_buf_id{};
    }
    return *this;
}

void ForgeBufGuard::reset() noexcept {
    if (BS_BUF_ID_IS_VALID(id_) && res_ && res_->vt && res_->vt->destroy_buf) {
        res_->vt->destroy_buf(res_->res, id_, next_retire(sync_));
    }
    id_ = bs_buf_id{};
}

ResourceMgr::ResourceMgr(const ResourceDeps &deps) noexcept
    : deps_(deps), lock_(BS_LOCK_INIT), next_handle_(1000u), bufs_(), texs_(), pals_() {}

ResourceMgr::~ResourceMgr() noexcept {
    LockGuard guard(&lock_);
    if (deps_.sync_svc && deps_.sync_svc->vt && deps_.sync_svc->vt->wait_idle) {
        deps_.sync_svc->vt->wait_idle(deps_.sync_svc->sync, 2000u);
    }
    bufs_.clear();
    texs_.clear();
    pals_.clear();
}

ResourceMgr::BufEntry *ResourceMgr::find_buf(uint32_t dev_h, uint32_t h) noexcept {
    for (auto &b : bufs_) {
        if (b && b->dev_h == dev_h && b->handle == h) return b.get();
    }
    return nullptr;
}

ResourceMgr::TexEntry *ResourceMgr::find_tex(uint32_t dev_h, uint32_t h) noexcept {
    for (auto &t : texs_) {
        if (t && t->dev_h == dev_h && t->handle == h) return t.get();
    }
    return nullptr;
}

} // namespace d3d8
