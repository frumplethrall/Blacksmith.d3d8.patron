/*
 * d3d8.patron/src/p_d3d8_resources_io.cpp
 * Read-only resource metadata accessors and CPU buffer I/O for DrawEngine,
 * ProcessVertices, and higher-order patch tessellation.
 */
#include "p_d3d8_resources_priv.hpp"
#include "p_d3d8_formats.hpp"

namespace d3d8 {

bool ResourceMgr::get_buf_info(uint32_t dev_h, uint32_t buf_h, BufInfo &out) noexcept {
    bs_mem::zero_obj(out);
    LockGuard guard(&lock_);
    BufEntry *b = find_buf(dev_h, buf_h);
    if (!b) return false;
    out.id = b->gpu.id();
    out.byte_size = b->byte_size;
    out.format = b->format;
    out.fvf = b->fvf;
    out.is_index = b->is_index;
    return true;
}

bool ResourceMgr::get_tex_info(uint32_t dev_h, uint32_t tex_h, TexInfo &out) noexcept {
    bs_mem::zero_obj(out);
    LockGuard guard(&lock_);
    TexEntry *t = find_tex(dev_h, tex_h);
    if (!t) return false;
    const FormatDesc *fd = find_format(t->format);
    out.id = t->gpu.id();
    out.kind = t->kind;
    out.format = t->format;
    out.mtl_fmt = fd ? fd->mtl_fmt : BS_CORE_FMT_BGRA8_UNORM;
    out.width = t->width;
    out.height = t->height;
    return true;
}

int ResourceMgr::read_buf_cpu(uint32_t dev_h, uint32_t buf_h, uint32_t off,
                              void *dst, uint32_t bytes) noexcept {
    if (!dst || bytes == 0u) return P_D3D8_ERR_INVALID;
    LockGuard guard(&lock_);
    BufEntry *b = find_buf(dev_h, buf_h);
    if (!b || off > b->byte_size || bytes > b->byte_size - off) return P_D3D8_ERR_INVALID;
    if (!b->shadow.empty() && off + bytes <= b->shadow.size()) {
        bs_mem_copy(nullptr, dst, bytes, b->shadow.data() + off, bytes);
        return P_D3D8_OK;
    }
    if (b->gpu.valid() && deps_.frame_svc && deps_.frame_svc->vt &&
        deps_.frame_svc->vt->readback_buffer) {
        int rc = deps_.frame_svc->vt->readback_buffer(deps_.frame_svc->cmd, b->gpu.id(),
                                                      off, dst, bytes);
        return (rc == 0) ? P_D3D8_OK : P_D3D8_ERR_INVALID;
    }
    return P_D3D8_ERR_INVALID;
}

int ResourceMgr::write_buf_cpu(uint32_t dev_h, uint32_t buf_h, uint32_t off,
                               const void *src, uint32_t bytes) noexcept {
    if (!src || bytes == 0u) return P_D3D8_ERR_INVALID;
    LockGuard guard(&lock_);
    BufEntry *b = find_buf(dev_h, buf_h);
    if (!b || off > b->byte_size || bytes > b->byte_size - off) return P_D3D8_ERR_INVALID;
    if (!b->shadow.empty() && off + bytes <= b->shadow.size()) {
        bs_mem_copy(nullptr, b->shadow.data() + off, bytes, src, bytes);
    }
    if (b->gpu.valid() && deps_.res_svc && deps_.res_svc->vt && deps_.res_svc->vt->update_buf) {
        int rc = deps_.res_svc->vt->update_buf(deps_.res_svc->res, b->gpu.id(), off, src, bytes);
        return (rc == 0) ? P_D3D8_OK : P_D3D8_ERR_INVALID;
    }
    return P_D3D8_OK;
}

void ResourceMgr::set_pre_copy_hook(DeviceMgr::DestroyHookFn fn, void *ctx) noexcept {
    LockGuard guard(&lock_);
    copy_hook_ = fn;
    copy_ctx_ = ctx;
}

} // namespace d3d8
