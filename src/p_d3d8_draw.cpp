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

struct ArgBindIn {
    const ResolvedDrawState &ds;
    const ResolvedShaders   &sh;
    const TexInfo           *texs;
    const DrawOverride      &ov;
};

bool bind_argbuf_45(const DrawDeps &d, DrawEngine::Impl &im,
                    DevDrawCtx &ctx, const ArgBindIn &in) noexcept {
    bs_buf_id vsu_b{}, vsc_b{}, fsu_b{}, fsc_b{}, pal_b{};
    uint32_t vsu_o = 0u, vsc_o = 0u, fsu_o = 0u, fsc_o = 0u, pal_o = 0u;
    if (!im.tongs_upload(d, &in.ds.vs_u, sizeof(in.ds.vs_u), vsu_b, vsu_o)) return false;
    if (!im.tongs_upload(d, in.sh.vs_c, sizeof(in.sh.vs_c), vsc_b, vsc_o)) return false;
    if (!im.tongs_upload(d, &in.ds.fs_u, sizeof(in.ds.fs_u), fsu_b, fsu_o)) return false;
    if (!im.tongs_upload(d, in.sh.ps_c, sizeof(in.sh.ps_c), fsc_b, fsc_o)) return false;
    if (in.ds.palette_count > 0u && d.state) {
        bs_mem::Vec<float> pal;
        pal.resize(static_cast<size_t>(in.ds.palette_count) * 16u);
        if (pal.size() >= static_cast<size_t>(in.ds.palette_count) * 16u) {
            uint32_t n = d.state->copy_world_palette(ctx.dev_h, pal.data(), in.ds.palette_count);
            if (n > 0u) im.tongs_upload(d, pal.data(), n * 64u, pal_b, pal_o);
        }
    }
    uint32_t arg_off = 0u, ridx = 0u, epoch = 0u;
    if (im.bind_vt.stream_alloc(im.tongs_stream, kArgBufBytes, &arg_off, &ridx, &epoch) != 0)
        return false;
    bs_tongs_entry_t e[kAbTotalSlots]{};
    for (uint32_t i = 0u; i < kAbTotalSlots; ++i) e[i].byte_offset = arg_off + i * 8u;
    for (uint32_t s = 0u; s < kMaxStages; ++s) {
        const TexInfo &ti = in.texs[s];
        bool ok = BS_TEX_ID_IS_VALID(ti.id);
        e[kAbTex2dBase + s].kind = BS_TONGS_KIND_TEXTURE;
        e[kAbTex2dBase + s].handle_raw = (ok && ti.kind == P_D3D8_TEX_KIND_2D)
            ? ti.id.raw : im.white_tex_2d.raw;
        e[kAbTexCubeBase + s].kind = BS_TONGS_KIND_TEXTURE;
        e[kAbTexCubeBase + s].handle_raw = (ok && ti.kind == P_D3D8_TEX_KIND_CUBE) ? ti.id.raw : 0ull;
        e[kAbTex3dBase + s].kind = BS_TONGS_KIND_TEXTURE;
        e[kAbTex3dBase + s].handle_raw = (ok && ti.kind == P_D3D8_TEX_KIND_VOLUME) ? ti.id.raw : 0ull;
        e[kAbSamplerBase + s].kind = BS_TONGS_KIND_SAMPLER;
        e[kAbSamplerBase + s].handle_raw = im.get_smp(d, in.ds.samplers[s]).raw;
        e[kAbVtxStreamBase + s].kind = BS_TONGS_KIND_BUFFER;
        if (s == 0u && BS_BUF_ID_IS_VALID(in.ov.vtx0_buf)) {
            e[kAbVtxStreamBase].handle_raw = in.ov.vtx0_buf.raw;
            e[kAbVtxStreamBase].extra_u64 = in.ov.vtx0_off;
        } else if (in.ds.vb_h[s] != 0u && d.res) {
            e[kAbVtxStreamBase + s].handle_raw = d.res->lookup_buf(ctx.dev_h, in.ds.vb_h[s]).raw;
        }
    }
    e[kAbVsUniforms].kind = BS_TONGS_KIND_BUFFER;
    e[kAbVsUniforms].handle_raw = vsu_b.raw;
    e[kAbVsUniforms].extra_u64 = vsu_o;
    e[kAbVsConsts].kind = BS_TONGS_KIND_BUFFER;
    e[kAbVsConsts].handle_raw = vsc_b.raw;
    e[kAbVsConsts].extra_u64 = vsc_o;
    e[kAbVsPalette].kind = BS_TONGS_KIND_BUFFER;
    e[kAbVsPalette].handle_raw = pal_b.raw;
    e[kAbVsPalette].extra_u64 = pal_o;
    e[kAbFsUniforms].kind = BS_TONGS_KIND_BUFFER;
    e[kAbFsUniforms].handle_raw = fsu_b.raw;
    e[kAbFsUniforms].extra_u64 = fsu_o;
    e[kAbFsConsts].kind = BS_TONGS_KIND_BUFFER;
    e[kAbFsConsts].handle_raw = fsc_b.raw;
    e[kAbFsConsts].extra_u64 = fsc_o;
    bs_buf_id hb = im.bind_vt.heap_buf(im.tongs);
    if (im.bind_vt.write_batch(im.tongs, hb, e, kAbTotalSlots) != 0) return false;
    return im.bind_vt.table_bind(im.tongs, ctx.enc, kDrawArgBufSlot, hb, arg_off) == 0;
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
