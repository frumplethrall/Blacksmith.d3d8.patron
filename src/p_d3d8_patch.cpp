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

} // namespace d3d8
