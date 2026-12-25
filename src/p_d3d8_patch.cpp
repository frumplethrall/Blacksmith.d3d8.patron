/*
 * d3d8.patron/src/p_d3d8_patch.cpp
 * Direct3D 8 software ProcessVertices (FFP XYZ -> XYZRHW transform into dest VB)
 * and higher-order RectPatch / TriPatch / DeletePatch tessellation.
 */
#include "p_d3d8_draw_priv.hpp"
#include <utility>

namespace d3d8 {
namespace {

uint32_t fvf_stride_guess(uint32_t fvf, uint32_t fallback) noexcept {
    if (fvf == 0u) return fallback;
    uint32_t sz = ((fvf & 0x0Eu) == 0x04u) ? 16u : 12u;
    if ((fvf & 0x10u) != 0u) sz += 12u;
    if ((fvf & 0x20u) != 0u) sz += 4u;
    if ((fvf & 0x40u) != 0u) sz += 4u;
    if ((fvf & 0x80u) != 0u) sz += 4u;
    uint32_t tc = (fvf >> 8u) & 0x0Fu;
    sz += tc * 8u;
    return sz > 0u ? sz : fallback;
}

void xform_pos_to_rhw(const float pos[3], const float wvp[16],
                      const bs_core_viewport_scissor_t &vp, float out[4]) noexcept {
    float cx = pos[0] * wvp[0] + pos[1] * wvp[4] + pos[2] * wvp[8] + wvp[12];
    float cy = pos[0] * wvp[1] + pos[1] * wvp[5] + pos[2] * wvp[9] + wvp[13];
    float cz = pos[0] * wvp[2] + pos[1] * wvp[6] + pos[2] * wvp[10] + wvp[14];
    float cw = pos[0] * wvp[3] + pos[1] * wvp[7] + pos[2] * wvp[11] + wvp[15];
    float rhw = (cw > 1e-6f || cw < -1e-6f) ? (1.0f / cw) : 1.0f;
    out[0] = vp.vp_x + (cx * rhw + 1.0f) * 0.5f * vp.vp_w;
    out[1] = vp.vp_y + (1.0f - cy * rhw) * 0.5f * vp.vp_h;
    out[2] = cz * rhw;
    out[3] = rhw;
}

} // namespace

int DrawEngine::process_vertices(const p_d3d8_wire_proc_vtx_req_t &req) noexcept {
    if (req.vtx_count == 0u || req.dst_vb_h == 0u || !deps_.res || !deps_.state || !deps_.shaders)
        return P_D3D8_ERR_INVALID;
    PassTargets t{};
    ResolvedDrawState ds{};
    {
        LockGuard g(&lock_);
        if (!impl_ || !impl_->resolve_targets(deps_, req.dev_h, t)) return P_D3D8_ERR_INVALID;
    }
    DrawStateInput in{};
    bs_mem::zero_obj(in);
    in.dev_h = req.dev_h;
    in.rt_w = t.width;
    in.rt_h = t.height;
    in.fvf_or_vs = deps_.shaders->active_vs_handle(req.dev_h);
    if (deps_.state->build_draw_state(in, ds) != P_D3D8_OK) return P_D3D8_ERR_INVALID;
    BufInfo sbi{}, dbi{};
    if (!deps_.res->get_buf_info(req.dev_h, ds.vb_h[0], sbi) ||
        !deps_.res->get_buf_info(req.dev_h, req.dst_vb_h, dbi)) {
        return P_D3D8_ERR_INVALID;
    }
    uint32_t s_str = ds.vb_stride[0] > 0u ? ds.vb_stride[0] : fvf_stride_guess(sbi.fvf, 16u);
    uint32_t d_str = fvf_stride_guess(dbi.fvf, 16u);
    if (s_str < 12u || d_str < 16u) return P_D3D8_ERR_INVALID;
    bs_mem::Vec<uint8_t> sbuf, dbuf;
    sbuf.resize(static_cast<size_t>(req.vtx_count) * s_str);
    dbuf.resize(static_cast<size_t>(req.vtx_count) * d_str);
    if (deps_.res->read_buf_cpu(req.dev_h, ds.vb_h[0], req.src_start * s_str,
                                sbuf.data(), req.vtx_count * s_str) != P_D3D8_OK) {
        return P_D3D8_ERR_INVALID;
    }
    for (uint32_t i = 0u; i < req.vtx_count; ++i) {
        const uint8_t *sp = sbuf.data() + static_cast<size_t>(i) * s_str;
        uint8_t *dp = dbuf.data() + static_cast<size_t>(i) * d_str;
        float pos[3]{}, rhw[4]{};
        bs_mem_copy(nullptr, pos, 12u, sp, 12u);
        xform_pos_to_rhw(pos, ds.vs_u.wvp, ds.vp_sc, rhw);
        bs_mem_copy(nullptr, dp, 16u, rhw, 16u);
        uint32_t tail_s = s_str > 12u ? (s_str - 12u) : 0u;
        uint32_t tail_d = d_str > 16u ? (d_str - 16u) : 0u;
        uint32_t cpy = tail_s < tail_d ? tail_s : tail_d;
        if (cpy > 0u) bs_mem_copy(nullptr, dp + 16u, cpy, sp + 12u, cpy);
    }
    return deps_.res->write_buf_cpu(req.dev_h, req.dst_vb_h, req.dst_idx * d_str,
                                    dbuf.data(), req.vtx_count * d_str);
}

namespace {

float bernstein(uint32_t deg, uint32_t i, float t) noexcept {
    float u = 1.0f - t;
    if (deg <= 1u) return i == 0u ? u : t;
    if (deg == 2u) return i == 0u ? (u * u) : (i == 1u ? 2.0f * u * t : t * t);
    if (i == 0u) return u * u * u;
    if (i == 1u) return 3.0f * u * u * t;
    if (i == 2u) return 3.0f * u * t * t;
    return t * t * t;
}

uint32_t clamp_seg(float v) noexcept {
    int n = static_cast<int>(v + 0.5f);
    if (n < 1) return 1u;
    return n > 16 ? 16u : static_cast<uint32_t>(n);
}

void eval_rect_grid(const uint8_t *cp, uint32_t v_str, const PatchEntry &pe,
                    uint32_t su, uint32_t sv, bs_mem::Vec<uint8_t> &out_v) noexcept {
    uint32_t deg_u = pe.width > 1u ? (pe.width - 1u) : 1u;
    uint32_t deg_v = pe.height > 1u ? (pe.height - 1u) : 1u;
    if (deg_u > 3u) deg_u = 3u;
    if (deg_v > 3u) deg_v = 3u;
    uint32_t nf = v_str / 4u;
    out_v.resize(static_cast<size_t>(su + 1u) * (sv + 1u) * v_str);
    for (uint32_t iy = 0u; iy <= sv; ++iy) {
        float fv = static_cast<float>(iy) / static_cast<float>(sv);
        for (uint32_t ix = 0u; ix <= su; ++ix) {
            float fu = static_cast<float>(ix) / static_cast<float>(su);
            uint8_t *dst = out_v.data() + static_cast<size_t>(iy * (su + 1u) + ix) * v_str;
            bs_mem_copy(nullptr, dst, v_str, cp, v_str);
            float p[3] = {0.0f, 0.0f, 0.0f};
            for (uint32_t cj = 0u; cj <= deg_v; ++cj) {
                float bv = bernstein(deg_v, cj, fv);
                for (uint32_t ci = 0u; ci <= deg_u; ++ci) {
                    float w = bernstein(deg_u, ci, fu) * bv;
                    const uint8_t *c = cp + static_cast<size_t>(cj * pe.stride + ci) * v_str;
                    float cf[3]{};
                    bs_mem_copy(nullptr, cf, 12u, c, 12u);
                    for (uint32_t k = 0u; k < 3u && k < nf; ++k) p[k] += w * cf[k];
                }
            }
            if (nf >= 3u) bs_mem_copy(nullptr, dst, 12u, p, 12u);
        }
    }
}

void build_rect_indices(uint32_t su, uint32_t sv, bs_mem::Vec<uint16_t> &idx) noexcept {
    idx.resize(static_cast<size_t>(su) * sv * 6u);
    uint32_t k = 0u;
    for (uint32_t y = 0u; y < sv; ++y) {
        for (uint32_t x = 0u; x < su; ++x) {
            uint16_t i0 = static_cast<uint16_t>(y * (su + 1u) + x);
            uint16_t i1 = static_cast<uint16_t>(i0 + 1u);
            uint16_t i2 = static_cast<uint16_t>(i0 + su + 1u);
            uint16_t i3 = static_cast<uint16_t>(i2 + 1u);
            idx[k++] = i0;
            idx[k++] = i1;
            idx[k++] = i2;
            idx[k++] = i1;
            idx[k++] = i3;
            idx[k++] = i2;
        }
    }
}

bool resolve_patch_entry(DrawImpl &im, const p_d3d8_wire_patch_req_t &req, PatchEntry &pe) noexcept {
    PatchEntry *cached = nullptr;
    if (req.handle != 0u) {
        for (size_t i = 0u; i < im.patches.size(); ++i) {
            if (im.patches[i] && im.patches[i]->dev_h == req.dev_h &&
                im.patches[i]->handle == req.handle) cached = im.patches[i].get();
        }
    }
    if (req.has_info != 0u) {
        pe = {req.dev_h, req.handle, req.kind, req.start_vtx, req.width, req.height,
              req.stride > 0u ? req.stride : req.width, req.basis, req.order};
        if (req.handle != 0u && !cached) {
            auto np = bs_mem::make_unique<PatchEntry>(pe);
            if (np) im.patches.push_back(std::move(np));
        } else if (cached) {
            *cached = pe;
        }
        return true;
    }
    if (!cached) return false;
    pe = *cached;
    return true;
}

} // namespace

int DrawEngine::patch_draw(const p_d3d8_wire_patch_req_t &req) noexcept {
    if (!deps_.devs || !deps_.devs->has_device(req.dev_h) || !impl_) return P_D3D8_ERR_INVALID;
    if (req.kind == 2u) {
        LockGuard g(&lock_);
        for (size_t i = 0u; i < impl_->patches.size(); ++i) {
            if (impl_->patches[i] && impl_->patches[i]->dev_h == req.dev_h &&
                impl_->patches[i]->handle == req.handle) impl_->patches[i].reset();
        }
        return P_D3D8_OK;
    }
    PatchEntry pe{};
    {
        LockGuard g(&lock_);
        if (!resolve_patch_entry(*impl_, req, pe)) return P_D3D8_ERR_INVALID;
    }
    if (pe.width < 2u || pe.height < 2u || !deps_.res || !deps_.state) return P_D3D8_OK;
    float s0 = 1.0f, s1 = 1.0f;
    if (req.segs_ptr != 0ull) {
        const float *sp = reinterpret_cast<const float *>(static_cast<uintptr_t>(req.segs_ptr));
        s0 = sp[0];
        s1 = sp[1];
    }
    uint32_t su = clamp_seg(s0), sv = clamp_seg(s1);
    p_d3d8_wire_stream_req_t sq{req.dev_h, 0x80000000u, 0u, 0u}, sr{};
    if (deps_.state->set_stream(sq, sr) != P_D3D8_OK || sr.buf_h == 0u || sr.stride < 12u)
        return P_D3D8_OK;
    uint32_t cp_cnt = pe.height * pe.stride;
    bs_mem::Vec<uint8_t> cp_raw, verts;
    cp_raw.resize(static_cast<size_t>(cp_cnt) * sr.stride);
    if (deps_.res->read_buf_cpu(req.dev_h, sr.buf_h, pe.start_vtx * sr.stride,
                                cp_raw.data(), cp_cnt * sr.stride) != P_D3D8_OK)
        return P_D3D8_OK;
    eval_rect_grid(cp_raw.data(), sr.stride, pe, su, sv, verts);
    bs_mem::Vec<uint16_t> idx;
    build_rect_indices(su, sv, idx);
    p_d3d8_wire_draw_up_req_t up{};
    up.vtx_ptr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(verts.data()));
    up.idx_ptr = static_cast<uint64_t>(reinterpret_cast<uintptr_t>(idx.data()));
    up.dev_h = req.dev_h;
    up.prim_type = 4u;
    up.prim_count = su * sv * 2u;
    up.vtx_stride = sr.stride;
    up.num_verts = (su + 1u) * (sv + 1u);
    up.idx_fmt = 101u;
    up.vtx_bytes = static_cast<uint32_t>(verts.size());
    up.idx_bytes = static_cast<uint32_t>(idx.size() * 2u);
    return draw_indexed_up(up);
}

} // namespace d3d8
