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

int fail_res(p_d3d8_wire_res_rep_t &out, int rc) noexcept {
    out.status = rc;
    return rc;
}

uint64_t next_retire(const bs_forge_sync_service_v1_t *sync) noexcept {
    if (sync && sync->vt && sync->vt->submitted_serial) {
        return sync->vt->submitted_serial(sync->sync);
    }
    return 0ull;
}

class ForgeEncGuard final : NonCopyable {
public:
    explicit ForgeEncGuard(const bs_forge_frame_service_v1_t *f) noexcept
        : frame_(f), enc_(nullptr) {
        if (f && f->vt && f->vt->enc_create) enc_ = f->vt->enc_create(f->cmd, 0u);
    }
    ~ForgeEncGuard() noexcept {
        if (enc_ && frame_ && frame_->vt && frame_->vt->enc_destroy) frame_->vt->enc_destroy(enc_);
    }
    struct bs_core_cmd_enc *get() const noexcept { return enc_; }

private:
    const bs_forge_frame_service_v1_t *frame_;
    struct bs_core_cmd_enc            *enc_;
};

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

int ResourceMgr::create_buf(const p_d3d8_wire_buf_create_req_t &req,
                            p_d3d8_wire_res_rep_t &out) noexcept {
    bs_mem::zero_obj(out);
    if (req.byte_size == 0u || req.pool > P_D3D8_POOL_SYSTEMMEM ||
        !deps_.devs || !deps_.devs->has_device(req.dev_h)) {
        return fail_res(out, P_D3D8_ERR_INVALID);
    }
    auto entry = bs_mem::make_unique<BufEntry>();
    if (!entry) return fail_res(out, P_D3D8_ERR_NOMEM);
    entry->dev_h = req.dev_h;
    entry->byte_size = req.byte_size;
    entry->usage = req.usage;
    entry->fvf = req.fvf;
    entry->format = req.format;
    entry->pool = req.pool;
    entry->is_index = req.is_index;
    if (req.pool != P_D3D8_POOL_SYSTEMMEM && deps_.res_svc && deps_.res_svc->vt &&
        deps_.res_svc->vt->create_buf) {
        entry->gpu = ForgeBufGuard(deps_.res_svc, deps_.sync_svc,
            deps_.res_svc->vt->create_buf(deps_.res_svc->res, req.byte_size, nullptr, 0u));
        if (!entry->gpu.valid()) return fail_res(out, P_D3D8_ERR_NOMEM);
    }
    if (req.pool != P_D3D8_POOL_DEFAULT) entry->shadow.resize(req.byte_size);
    uint32_t h = 0u;
    {
        LockGuard guard(&lock_);
        h = next_handle_++;
        entry->handle = h;
        bufs_.push_back(static_cast<bs_mem::Unique<BufEntry> &&>(entry));
    }
    if (req.pool == P_D3D8_POOL_DEFAULT) deps_.devs->add_default_pool_ref(req.dev_h, 1);
    out = {P_D3D8_OK, h, 0u, 0u};
    return P_D3D8_OK;
}

int ResourceMgr::destroy_buf(uint32_t dev_h, uint32_t buf_h) noexcept {
    bool is_default = false;
    {
        LockGuard guard(&lock_);
        size_t idx = bufs_.size();
        for (size_t i = 0u; i < bufs_.size(); ++i) {
            if (bufs_[i] && bufs_[i]->dev_h == dev_h && bufs_[i]->handle == buf_h) {
                idx = i;
                break;
            }
        }
        if (idx >= bufs_.size()) return P_D3D8_ERR_INVALID;
        is_default = (bufs_[idx]->pool == P_D3D8_POOL_DEFAULT);
        bufs_[idx] = static_cast<bs_mem::Unique<BufEntry> &&>(bufs_[bufs_.size() - 1u]);
        bufs_.pop_back();
    }
    if (is_default && deps_.devs) deps_.devs->add_default_pool_ref(dev_h, -1);
    return P_D3D8_OK;
}

int ResourceMgr::upload_buf(const p_d3d8_wire_buf_upload_req_t &req) noexcept {
    if (req.data_ptr == 0ull || req.byte_size == 0u) return P_D3D8_ERR_INVALID;
    const void *src = reinterpret_cast<const void *>(static_cast<uintptr_t>(req.data_ptr));
    LockGuard guard(&lock_);
    BufEntry *b = find_buf(req.dev_h, req.buf_h);
    if (!b || req.offset > b->byte_size || req.byte_size > (b->byte_size - req.offset)) {
        return P_D3D8_ERR_INVALID;
    }
    if (!b->shadow.empty()) {
        bs_mem_copy(nullptr, b->shadow.data() + req.offset, b->byte_size - req.offset,
                    src, req.byte_size);
    }
    if (!b->gpu.valid() || !deps_.res_svc || !deps_.res_svc->vt) return P_D3D8_OK;
    if ((req.lock_flags & P_D3D8_LOCK_DISCARD) != 0u && req.offset == 0u &&
        req.byte_size == b->byte_size && deps_.res_svc->vt->create_buf) {
        ForgeBufGuard fresh(deps_.res_svc, deps_.sync_svc,
            deps_.res_svc->vt->create_buf(deps_.res_svc->res, b->byte_size, src, req.byte_size));
        if (fresh.valid()) {
            b->gpu = static_cast<ForgeBufGuard &&>(fresh);
            return P_D3D8_OK;
        }
    }
    if (deps_.res_svc->vt->update_buf) {
        int rc = deps_.res_svc->vt->update_buf(deps_.res_svc->res, b->gpu.id(),
                                               req.offset, src, req.byte_size);
        return (rc == 0) ? P_D3D8_OK : P_D3D8_ERR_INVALID;
    }
    return P_D3D8_OK;
}

int ResourceMgr::create_tex(const p_d3d8_wire_tex_create_req_t &req,
                            p_d3d8_wire_res_rep_t &out) noexcept {
    bs_mem::zero_obj(out);
    const FormatDesc *fmt = find_format(req.format);
    if (!fmt || req.width == 0u || req.height == 0u || req.pool > P_D3D8_POOL_SYSTEMMEM ||
        !deps_.devs || !deps_.devs->has_device(req.dev_h)) {
        return fail_res(out, fmt ? P_D3D8_ERR_INVALID : P_D3D8_ERR_NOTAVAIL);
    }
    uint32_t depth = (req.kind == P_D3D8_TEX_KIND_VOLUME && req.depth > 0u) ? req.depth : 1u;
    uint32_t levels = (req.kind == P_D3D8_TEX_KIND_SURFACE)
                          ? 1u : calc_mip_levels(req.width, req.height, depth, req.levels);
    auto entry = bs_mem::make_unique<TexEntry>();
    if (!entry) return fail_res(out, P_D3D8_ERR_NOMEM);
    entry->dev_h = req.dev_h;
    entry->kind = req.kind;
    entry->width = req.width;
    entry->height = req.height;
    entry->depth = depth;
    entry->levels = levels;
    entry->usage = req.usage;
    entry->format = req.format;
    entry->pool = req.pool;
    entry->lockable = req.lockable;
    if (req.pool != P_D3D8_POOL_SYSTEMMEM && deps_.res_svc && deps_.res_svc->vt &&
        deps_.res_svc->vt->create_tex) {
        bs_core_texture_desc_t td{};
        td.width = req.width;
        td.height = req.height;
        td.pixel_format = fmt->mtl_fmt;
        td.mip_levels = levels;
        td.sample_count = 1u;
        uint32_t tt = (req.kind == P_D3D8_TEX_KIND_CUBE) ? 2u
                      : (req.kind == P_D3D8_TEX_KIND_VOLUME ? 3u : 0u);
        uint32_t layers = (req.kind == P_D3D8_TEX_KIND_CUBE) ? 6u
                          : (req.kind == P_D3D8_TEX_KIND_VOLUME ? depth : 1u);
        uint32_t base_use = ((fmt->flags & kFmtDepth) != 0u) ? 0x2u
                            : (((req.usage & P_D3D8_USAGE_RENDERTARGET) != 0u) ? 0x3u : 0x9u);
        td.usage_flags = base_use | (tt << 8) | (layers << 16);
        entry->gpu = ForgeTexGuard(deps_.res_svc, deps_.sync_svc,
                                   deps_.res_svc->vt->create_tex(deps_.res_svc->res, &td));
        if (!entry->gpu.valid()) return fail_res(out, P_D3D8_ERR_NOMEM);
    }
    if (req.pool != P_D3D8_POOL_DEFAULT) {
        entry->shadow.resize(calc_surface_bytes(*fmt, req.width, req.height));
    }
    uint32_t h = 0u;
    {
        LockGuard guard(&lock_);
        h = next_handle_++;
        entry->handle = h;
        texs_.push_back(static_cast<bs_mem::Unique<TexEntry> &&>(entry));
    }
    if (req.pool == P_D3D8_POOL_DEFAULT) deps_.devs->add_default_pool_ref(req.dev_h, 1);
    out = {P_D3D8_OK, h, levels, 0u};
    return P_D3D8_OK;
}

int ResourceMgr::destroy_tex(uint32_t dev_h, uint32_t tex_h) noexcept {
    bool is_default = false;
    {
        LockGuard guard(&lock_);
        size_t idx = texs_.size();
        for (size_t i = 0u; i < texs_.size(); ++i) {
            if (texs_[i] && texs_[i]->dev_h == dev_h && texs_[i]->handle == tex_h) {
                idx = i;
                break;
            }
        }
        if (idx >= texs_.size()) return P_D3D8_ERR_INVALID;
        is_default = (texs_[idx]->pool == P_D3D8_POOL_DEFAULT);
        texs_[idx] = static_cast<bs_mem::Unique<TexEntry> &&>(texs_[texs_.size() - 1u]);
        texs_.pop_back();
    }
    if (is_default && deps_.devs) deps_.devs->add_default_pool_ref(dev_h, -1);
    return P_D3D8_OK;
}

int ResourceMgr::blit_buf_to_tex(const TexEntry &tex, const void *src, uint32_t src_bytes,
                                 const p_d3d8_wire_tex_upload_req_t &req,
                                 uint32_t dst_pitch) noexcept {
    if (!tex.gpu.valid() || !deps_.res_svc || !deps_.frame_svc || !deps_.disp_svc) return P_D3D8_OK;
    if (!deps_.res_svc->vt->create_buf || !deps_.frame_svc->vt->emit_blit_copy) return P_D3D8_OK;
    ForgeBufGuard stg(deps_.res_svc, deps_.sync_svc,
                      deps_.res_svc->vt->create_buf(deps_.res_svc->res, src_bytes, src, src_bytes));
    if (!stg.valid()) return P_D3D8_ERR_NOMEM;
    ForgeEncGuard enc(deps_.frame_svc);
    struct bs_core_cmd_enc *raw = enc.get();
    if (!raw) return P_D3D8_ERR_NOMEM;
    deps_.frame_svc->vt->enc_begin(raw);
    bs_anvil_blit_ids_t ids{};
    ids.src_buf = stg.id();
    ids.dst_tex = tex.gpu.id();
    bs_core_blit_copy_t cp{};
    cp.copy_kind = 2u;
    cp.dst_offset = (req.x & 0xFFFFu) | ((req.y & 0xFFFFu) << 16);
    cp.byte_size = src_bytes;
    cp.width = req.width;
    cp.height = req.height;
    cp.bytes_per_row = dst_pitch;
    cp.reserved = (req.mip & 0xFFFFu) | ((req.slice & 0xFFFFu) << 16);
    deps_.frame_svc->vt->emit_blit_copy(deps_.frame_svc->anvil, raw, &ids, &cp);
    deps_.frame_svc->vt->enc_end(raw);
    uint64_t seq = deps_.devs ? deps_.devs->next_commit_seq() : 1ull;
    deps_.disp_svc->vt->commit_encoders(deps_.disp_svc->display, &raw, 1u, seq);
    if (deps_.sync_svc && deps_.sync_svc->vt && deps_.sync_svc->vt->wait_idle) {
        deps_.sync_svc->vt->wait_idle(deps_.sync_svc->sync, 2000u);
    }
    return P_D3D8_OK;
}

int ResourceMgr::upload_tex_locked(TexEntry &tex,
                                   const p_d3d8_wire_tex_upload_req_t &req) noexcept {
    const auto *src = reinterpret_cast<const uint8_t *>(static_cast<uintptr_t>(req.data_ptr));
    const FormatDesc *fmt = find_format(tex.format);
    if (!fmt || req.mip >= tex.levels) return P_D3D8_ERR_INVALID;
    uint32_t src_pitch = req.row_pitch ? req.row_pitch : calc_row_pitch(*fmt, req.width);
    uint32_t dst_pitch = calc_dst_row_pitch(*fmt, req.width);
    uint32_t rows = (req.height + fmt->block_dim - 1u) / fmt->block_dim;
    if (rows == 0u) rows = 1u;
    if (req.mip == 0u && req.slice == 0u && !tex.shadow.empty() && req.x == 0u && req.y == 0u &&
        req.width == tex.width && req.height == tex.height) {
        uint32_t dst_s = calc_row_pitch(*fmt, tex.width);
        for (uint32_t y = 0u; y < rows; ++y) {
            bs_mem_copy(nullptr, tex.shadow.data() + static_cast<size_t>(y) * dst_s, dst_s,
                        src + static_cast<size_t>(y) * src_pitch, dst_s);
        }
    }
    if (!tex.gpu.valid()) return P_D3D8_OK;
    if ((fmt->flags & kFmtConv) != 0u) {
        bs_mem::Vec<uint8_t> tmp(static_cast<size_t>(dst_pitch) * req.height);
        const uint32_t *pal = pals_.active_entries(req.dev_h);
        ConvertRect cr{fmt, src, src_pitch, tmp.data(), dst_pitch, req.width, req.height, pal};
        if (!convert_surface_rows(cr)) return P_D3D8_ERR_UNSUPP;
        return blit_buf_to_tex(tex, tmp.data(), static_cast<uint32_t>(tmp.size()), req, dst_pitch);
    }
    uint32_t need = dst_pitch * rows;
    if (src_pitch == dst_pitch && req.byte_size >= need) {
        return blit_buf_to_tex(tex, src, need, req, dst_pitch);
    }
    bs_mem::Vec<uint8_t> packed(need);
    for (uint32_t y = 0u; y < rows; ++y) {
        bs_mem_copy(nullptr, packed.data() + static_cast<size_t>(y) * dst_pitch, dst_pitch,
                    src + static_cast<size_t>(y) * src_pitch, dst_pitch);
    }
    return blit_buf_to_tex(tex, packed.data(), need, req, dst_pitch);
}

int ResourceMgr::upload_tex(const p_d3d8_wire_tex_upload_req_t &req) noexcept {
    if (req.data_ptr == 0ull || req.width == 0u || req.height == 0u) return P_D3D8_ERR_INVALID;
    LockGuard guard(&lock_);
    TexEntry *tex = find_tex(req.dev_h, req.tex_h);
    return tex ? upload_tex_locked(*tex, req) : P_D3D8_ERR_INVALID;
}

int ResourceMgr::blit_tex_to_tex(bs_tex_id src, bs_tex_id dst,
                                 const p_d3d8_wire_tex_copy_req_t &req) noexcept {
    if (!BS_TEX_ID_IS_VALID(src) || !BS_TEX_ID_IS_VALID(dst) ||
        !deps_.frame_svc || !deps_.disp_svc || !deps_.frame_svc->vt->emit_blit_copy) {
        return P_D3D8_OK;
    }
    ForgeEncGuard enc(deps_.frame_svc);
    struct bs_core_cmd_enc *raw = enc.get();
    if (!raw) return P_D3D8_ERR_NOMEM;
    deps_.frame_svc->vt->enc_begin(raw);
    bs_anvil_blit_ids_t ids{};
    ids.src_tex = src;
    ids.dst_tex = dst;
    bs_core_blit_copy_t cp{};
    cp.copy_kind = 3u;
    cp.src_offset = (req.src_x & 0xFFFFu) | ((req.src_y & 0xFFFFu) << 16);
    cp.dst_offset = (req.dst_x & 0xFFFFu) | ((req.dst_y & 0xFFFFu) << 16);
    cp.width = req.width;
    cp.height = req.height;
    cp.reserved = BS_CORE_T2T_PACK(req.src_mip, req.src_slice, req.dst_mip, req.dst_slice);
    deps_.frame_svc->vt->emit_blit_copy(deps_.frame_svc->anvil, raw, &ids, &cp);
    deps_.frame_svc->vt->enc_end(raw);
    uint64_t seq = deps_.devs ? deps_.devs->next_commit_seq() : 1ull;
    deps_.disp_svc->vt->commit_encoders(deps_.disp_svc->display, &raw, 1u, seq);
    if (deps_.sync_svc && deps_.sync_svc->vt && deps_.sync_svc->vt->wait_idle) {
        deps_.sync_svc->vt->wait_idle(deps_.sync_svc->sync, 2000u);
    }
    return P_D3D8_OK;
}

int ResourceMgr::copy_rects(const p_d3d8_wire_tex_copy_req_t &req) noexcept {
    LockGuard guard(&lock_);
    TexEntry *dst = find_tex(req.dev_h, req.dst_h);
    if (!dst) return P_D3D8_ERR_INVALID;
    bs_tex_id src_id{};
    uint32_t sw = 0u, sh = 0u;
    TexEntry *src = req.src_h ? find_tex(req.dev_h, req.src_h) : nullptr;
    if (src) {
        src_id = src->gpu.id();
        sw = src->width;
        sh = src->height;
    } else if (req.src_h == 0u && deps_.devs) {
        bs_tex_id ds{};
        p_d3d8_wire_pp_t pp{};
        if (!deps_.devs->get_implicit_targets(req.dev_h, src_id, ds, pp)) return P_D3D8_ERR_INVALID;
        sw = pp.bb_width;
        sh = pp.bb_height;
    } else {
        return P_D3D8_ERR_INVALID;
    }
    p_d3d8_wire_tex_copy_req_t r = req;
    if (r.width == 0u) r.width = (sw < dst->width) ? sw : dst->width;
    if (r.height == 0u) r.height = (sh < dst->height) ? sh : dst->height;
    if (src && !src->gpu.valid() && dst->gpu.valid() && !src->shadow.empty()) {
        p_d3d8_wire_tex_upload_req_t u{};
        u.data_ptr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(src->shadow.data()));
        u.dev_h = req.dev_h;
        u.tex_h = req.dst_h;
        u.mip = r.dst_mip;
        u.slice = r.dst_slice;
        u.x = r.dst_x;
        u.y = r.dst_y;
        u.width = r.width;
        u.height = r.height;
        u.byte_size = static_cast<uint32_t>(src->shadow.size());
        return upload_tex_locked(*dst, u);
    }
    if (BS_TEX_ID_IS_VALID(src_id) && dst->gpu.valid()) return blit_tex_to_tex(src_id, dst->gpu.id(), r);
    if (BS_TEX_ID_IS_VALID(src_id) && !dst->shadow.empty() && deps_.frame_svc &&
        deps_.frame_svc->vt->readback_texture) {
        const FormatDesc *df = find_format(dst->format);
        uint32_t pitch = df ? calc_row_pitch(*df, dst->width) : (dst->width * 4u);
        deps_.frame_svc->vt->readback_texture(deps_.frame_svc->cmd, src_id, 0u, 0u, 0u,
            r.width, r.height, pitch, dst->shadow.data(), static_cast<uint32_t>(dst->shadow.size()));
    }
    return P_D3D8_OK;
}

int ResourceMgr::set_palette(const p_d3d8_wire_palette_t &req) noexcept {
    if (!deps_.devs || !deps_.devs->has_device(req.dev_h)) return P_D3D8_ERR_INVALID;
    LockGuard guard(&lock_);
    return pals_.set(req.dev_h, req.palette_idx, req.entries);
}

int ResourceMgr::get_palette(uint32_t dev_h, uint32_t idx, p_d3d8_wire_palette_t &out) noexcept {
    out.dev_h = dev_h;
    out.palette_idx = idx;
    LockGuard guard(&lock_);
    return pals_.get(dev_h, idx, out.entries);
}

int ResourceMgr::bind_palette(uint32_t dev_h, uint32_t idx, uint32_t set_flag,
                              uint32_t &out_cur) noexcept {
    if (!deps_.devs || !deps_.devs->has_device(dev_h)) return P_D3D8_ERR_INVALID;
    LockGuard guard(&lock_);
    return pals_.bind(dev_h, idx, set_flag != 0u, out_cur);
}

int ResourceMgr::set_rt(const p_d3d8_wire_rt_set_req_t &req) noexcept {
    if (!deps_.devs || !deps_.devs->has_device(req.dev_h)) return P_D3D8_ERR_INVALID;
    {
        LockGuard guard(&lock_);
        if ((req.flags & 1u) != 0u && req.rt_h >= 1000u && !find_tex(req.dev_h, req.rt_h)) {
            return P_D3D8_ERR_INVALID;
        }
        if ((req.flags & 2u) != 0u && req.ds_h >= 1000u && !find_tex(req.dev_h, req.ds_h)) {
            return P_D3D8_ERR_INVALID;
        }
    }
    return deps_.devs->set_active_targets(req.dev_h, req.rt_h, req.ds_h, req.flags);
}

void ResourceMgr::destroy_device_resources(uint32_t dev_h) noexcept {
    uint32_t def_removed = 0u;
    {
        LockGuard guard(&lock_);
        for (size_t i = 0u; i < bufs_.size(); ) {
            if (bufs_[i] && bufs_[i]->dev_h == dev_h) {
                if (bufs_[i]->pool == P_D3D8_POOL_DEFAULT) ++def_removed;
                bufs_[i] = static_cast<bs_mem::Unique<BufEntry> &&>(bufs_[bufs_.size() - 1u]);
                bufs_.pop_back();
            } else {
                ++i;
            }
        }
        for (size_t i = 0u; i < texs_.size(); ) {
            if (texs_[i] && texs_[i]->dev_h == dev_h) {
                if (texs_[i]->pool == P_D3D8_POOL_DEFAULT) ++def_removed;
                texs_[i] = static_cast<bs_mem::Unique<TexEntry> &&>(texs_[texs_.size() - 1u]);
                texs_.pop_back();
            } else {
                ++i;
            }
        }
        pals_.erase_device(dev_h);
    }
    if (def_removed > 0u && deps_.devs) {
        deps_.devs->add_default_pool_ref(dev_h, -static_cast<int32_t>(def_removed));
    }
}

bs_buf_id ResourceMgr::lookup_buf(uint32_t dev_h, uint32_t buf_h) noexcept {
    LockGuard guard(&lock_);
    BufEntry *b = find_buf(dev_h, buf_h);
    return b ? b->gpu.id() : bs_buf_id{};
}

bs_tex_id ResourceMgr::lookup_tex(uint32_t dev_h, uint32_t tex_h) noexcept {
    LockGuard guard(&lock_);
    TexEntry *t = find_tex(dev_h, tex_h);
    return t ? t->gpu.id() : bs_tex_id{};
}

} // namespace d3d8
