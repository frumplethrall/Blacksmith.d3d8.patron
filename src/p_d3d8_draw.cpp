/*
 * d3d8.patron/src/p_d3d8_draw.cpp
 * Metal 4 Anvil render pass manager, deferred clear, 45-slot Tongs Tier-2
 * ArgBuf draw binder, triangle-fan lowering, DrawPrimitive*/UP, and readback.
 */
#include "p_d3d8_draw_priv.hpp"

namespace d3d8 {
namespace {

struct PrimInfo {
    uint8_t  core_prim, mul, add, is_fan;
    uint32_t topo_flag;
};

constexpr PrimInfo kPrimTbl[7] = {
    {BS_CORE_PRIM_POINT, 0u, 0u, 0u, BS_CORE_PSO_FLAG_TOPO_POINT},
    {BS_CORE_PRIM_POINT, 1u, 0u, 0u, BS_CORE_PSO_FLAG_TOPO_POINT},
    {BS_CORE_PRIM_LINE, 2u, 0u, 0u, BS_CORE_PSO_FLAG_TOPO_LINE},
    {BS_CORE_PRIM_LINE_STRIP, 1u, 1u, 0u, BS_CORE_PSO_FLAG_TOPO_LINE},
    {BS_CORE_PRIM_TRIANGLE, 3u, 0u, 0u, BS_CORE_PSO_FLAG_TOPO_TRIANGLE},
    {BS_CORE_PRIM_TRIANGLE_STRIP, 1u, 2u, 0u, BS_CORE_PSO_FLAG_TOPO_TRIANGLE},
    {BS_CORE_PRIM_TRIANGLE, 1u, 2u, 1u, BS_CORE_PSO_FLAG_TOPO_TRIANGLE},
};

bool ensure_enc_open(const DrawDeps &d, DrawEngine::Impl &im, DevDrawCtx &ctx) noexcept {
    if (!im.ensure_gpu_init(d) || !d.frame_svc || !d.frame_svc->vt) return false;
    if (!ctx.enc) ctx.enc = d.frame_svc->vt->enc_create(d.frame_svc->cmd, 0u);
    if (!ctx.enc) return false;
    if (!ctx.enc_open) {
        d.frame_svc->vt->enc_begin(ctx.enc);
        ctx.enc_open = true;
    }
    return true;
}

bool ensure_pass_open(const DrawDeps &d, DrawEngine::Impl &im,
                      DevDrawCtx &ctx, const PassTargets &t) noexcept {
    if (ctx.pass_open) {
        if (ctx.pass.color_tex.raw == t.color_tex.raw &&
            ctx.pass.depth_tex.raw == t.depth_tex.raw) {
            return true;
        }
        d.frame_svc->vt->emit_end_pass(d.frame_svc->anvil, ctx.enc);
        ctx.pass_open = false;
    }
    if (!ensure_enc_open(d, im, ctx)) return false;
    bs_core_pass_desc_t pd{};
    bs_anvil_pass_ids_t ids{};
    bs_mem::zero_obj(pd);
    bs_mem::zero_obj(ids);
    ids.color_id = t.color_tex;
    ids.color_requested = 1u;
    pd.load_action = ctx.pend_clr_c ? BS_CORE_LOAD_CLEAR : BS_CORE_LOAD_LOAD;
    pd.store_action = BS_CORE_STORE_STORE;
    for (uint32_t k = 0u; k < 4u; ++k) pd.clear_rgba[k] = ctx.clr_rgba[k];
    if (BS_TEX_ID_IS_VALID(t.depth_tex)) {
        ids.depth_id = t.depth_tex;
        ids.depth_requested = 1u;
        pd.depth_load_action = (ctx.pend_clr_d || ctx.pend_clr_s)
            ? BS_CORE_LOAD_CLEAR : BS_CORE_LOAD_LOAD;
        pd.depth_store_action = BS_CORE_STORE_STORE;
        pd.clear_depth = ctx.clr_z;
    }
    if (ctx.pend_clr_c || ctx.pend_clr_d || ctx.pend_clr_s) ctx.has_work = true;
    ctx.pend_clr_c = false;
    ctx.pend_clr_d = false;
    ctx.pend_clr_s = false;
    if (d.frame_svc->vt->emit_begin_pass(d.frame_svc->anvil, ctx.enc, &pd, nullptr, &ids) != 0)
        return false;
    ctx.pass = t;
    ctx.pass_open = true;
    return true;
}

} // namespace

void DrawEngine::Impl::flush_dev_locked(const DrawDeps &d, DevDrawCtx &ctx) noexcept {
    if (!ctx.pass_open && (ctx.pend_clr_c || ctx.pend_clr_d || ctx.pend_clr_s)) {
        PassTargets t{};
        if (resolve_targets(d, ctx.dev_h, t)) ensure_pass_open(d, *this, ctx, t);
    }
    if (ctx.pass_open && d.frame_svc && d.frame_svc->vt) {
        d.frame_svc->vt->emit_end_pass(d.frame_svc->anvil, ctx.enc);
        ctx.pass_open = false;
    }
    if (ctx.enc_open && d.frame_svc && d.frame_svc->vt) {
        d.frame_svc->vt->enc_end(ctx.enc);
        ctx.enc_open = false;
        if (ctx.has_work && d.disp_svc && d.disp_svc->vt && d.disp_svc->vt->commit_encoders) {
            uint64_t seq = d.devs ? d.devs->next_commit_seq() : 1ull;
            d.disp_svc->vt->commit_encoders(d.disp_svc->display, &ctx.enc, 1u, seq);
            if (tongs_stream && bind_vt.stream_begin) {
                bind_vt.stream_begin(tongs_stream, frame_counter++, 0u, 1u);
            }
        }
        ctx.has_work = false;
    }
}

} // namespace d3d8
