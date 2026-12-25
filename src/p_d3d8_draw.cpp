/*
 * d3d8.patron/src/p_d3d8_draw.cpp
 * Metal 4 Anvil render pass manager, deferred clear, 45-slot Tongs Tier-2
 * ArgBuf draw binder, triangle-fan lowering, DrawPrimitive/UP, and readback.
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

bool ensure_enc_open(const DrawDeps &d, DrawImpl &im, DevDrawCtx &ctx) noexcept {
    if (!im.ensure_gpu_init(d) || !d.frame_svc || !d.frame_svc->vt) return false;
    if (!ctx.enc) ctx.enc = d.frame_svc->vt->enc_create(d.frame_svc->cmd, 0u);
    if (!ctx.enc) return false;
    if (!ctx.enc_open) {
        d.frame_svc->vt->enc_begin(ctx.enc);
        ctx.enc_open = true;
    }
    return true;
}

bool ensure_pass_open(const DrawDeps &d, DrawImpl &im,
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

bool bind_argbuf_45(const DrawDeps &d, DrawImpl &im,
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

bool has_vertex_source(const DrawDeps &d, uint32_t dev_h, const ResolvedDrawState &ds,
                       const DrawOverride &ov, bool is_custom_vs) noexcept {
    if (BS_BUF_ID_IS_VALID(ov.vtx0_buf)) return true;
    if (!d.res) return false;
    if (!is_custom_vs) {
        return ds.vb_h[0] != 0u && BS_BUF_ID_IS_VALID(d.res->lookup_buf(dev_h, ds.vb_h[0]));
    }
    for (uint32_t s = 0u; s < kMaxStages; ++s) {
        if (ds.vb_h[s] != 0u && BS_BUF_ID_IS_VALID(d.res->lookup_buf(dev_h, ds.vb_h[s]))) {
            return true;
        }
    }
    return false;
}

bool prepare_draw(const DrawDeps &d, DrawImpl &im, DevDrawCtx &ctx,
                  uint32_t prim_type, const DrawOverride &ov, ResolvedDrawState &ds) noexcept {
    if (prim_type < 1u || prim_type > 6u || !d.state || !d.shaders) return false;
    PassTargets t{};
    if (!im.resolve_targets(d, ctx.dev_h, t)) return false;
    uint32_t th[kMaxStages]{};
    d.state->get_bound_textures(ctx.dev_h, th);
    TexInfo texs[kMaxStages]{};
    DrawStateInput in{};
    bs_mem::zero_obj(in);
    in.dev_h = ctx.dev_h;
    in.rt_w = t.width;
    in.rt_h = t.height;
    in.fvf_or_vs = d.shaders->active_vs_handle(ctx.dev_h);
    in.has_depth = BS_TEX_ID_IS_VALID(t.depth_tex) ? 1u : 0u;
    for (uint32_t s = 0u; s < kMaxStages; ++s) {
        if (th[s] != 0u && d.res && d.res->get_tex_info(ctx.dev_h, th[s], texs[s]))
            in.tex_kinds[s] = static_cast<uint8_t>(texs[s].kind);
    }
    if (d.state->build_draw_state(in, ds) != P_D3D8_OK) return false;
    if (ov.vtx0_stride > 0u) ds.vs_u.stream_strides[0] = ov.vtx0_stride;
    ResolvedShaders sh{};
    if (d.shaders->resolve_draw_shaders(ctx.dev_h, ds.ffp_key, sh) != P_D3D8_OK) return false;
    if (!has_vertex_source(d, ctx.dev_h, ds, ov, sh.is_custom_vs)) return false;
    PsoKey pk{sh.vs_lib.raw, sh.fs_lib.raw, t.color_fmt, t.depth_fmt, 1u,
              ds.blend_enable, ds.blend_factors, ds.write_mask, kPrimTbl[prim_type].topo_flag};
    if (ds.ffp_key.alpha_test_en) pk.pso_flags |= BS_CORE_PSO_FLAG_FS_DISCARD;
    bs_pso_id pid = im.get_pso(d, pk, sh.vs_entry, sh.fs_entry);
    bs_ds_id dsid = im.get_ds(d, ds.ds_desc);
    if (!BS_PSO_ID_IS_VALID(pid) || !BS_DS_ID_IS_VALID(dsid)) return false;
    if (!ensure_pass_open(d, im, ctx, t)) return false;
    bs_core_cmd_set_pso_ids_t pso_cmd{pid, bs_pso_id{}, 0u, 0u, 0u};
    bs_core_cmd_set_ds_ids_t ds_cmd{dsid, ds.stencil_ref, 0u, 0u, 0u};
    d.frame_svc->vt->enc_set_pso(ctx.enc, &pso_cmd);
    d.frame_svc->vt->enc_set_ds(ctx.enc, &ds_cmd);
    d.frame_svc->vt->enc_set_viewport_scissor(ctx.enc, &ds.vp_sc);
    d.frame_svc->vt->enc_set_raster_state(ctx.enc, &ds.raster);
    ArgBindIn abi{ds, sh, texs, ov};
    return bind_argbuf_45(d, im, ctx, abi);
}

} // namespace

int DrawEngine::scene_begin(uint32_t dev_h) noexcept {
    LockGuard g(&lock_);
    DevDrawCtx *ctx = impl_ ? impl_->find_or_create_dev(deps_, dev_h) : nullptr;
    if (!ctx) return P_D3D8_ERR_INVALID;
    ctx->in_scene = true;
    return P_D3D8_OK;
}

int DrawEngine::scene_end(uint32_t dev_h) noexcept {
    LockGuard g(&lock_);
    DevDrawCtx *ctx = impl_ ? impl_->find_or_create_dev(deps_, dev_h) : nullptr;
    if (!ctx) return P_D3D8_ERR_INVALID;
    ctx->in_scene = false;
    return P_D3D8_OK;
}

int DrawEngine::clear(const p_d3d8_wire_clear_req_t &req) noexcept {
    LockGuard g(&lock_);
    DevDrawCtx *ctx = impl_ ? impl_->find_or_create_dev(deps_, req.dev_h) : nullptr;
    if (!ctx) return P_D3D8_ERR_INVALID;
    if (ctx->pass_open && deps_.frame_svc && deps_.frame_svc->vt) {
        deps_.frame_svc->vt->emit_end_pass(deps_.frame_svc->anvil, ctx->enc);
        ctx->pass_open = false;
    }
    if ((req.flags & 1u) != 0u) {
        constexpr float s = 1.0f / 255.0f;
        ctx->clr_rgba[0] = static_cast<float>((req.color >> 16u) & 0xFFu) * s;
        ctx->clr_rgba[1] = static_cast<float>((req.color >> 8u) & 0xFFu) * s;
        ctx->clr_rgba[2] = static_cast<float>(req.color & 0xFFu) * s;
        ctx->clr_rgba[3] = static_cast<float>((req.color >> 24u) & 0xFFu) * s;
        ctx->pend_clr_c = true;
    }
    if ((req.flags & 2u) != 0u) {
        ctx->clr_z = req.z;
        ctx->pend_clr_d = true;
    }
    if ((req.flags & 4u) != 0u) {
        ctx->clr_stencil = req.stencil & 0xFFu;
        ctx->pend_clr_s = true;
    }
    return P_D3D8_OK;
}

namespace {

bool emit_draw_nonidx(const DrawDeps &d, DrawImpl &im, DevDrawCtx &ctx,
                      uint32_t prim_type, uint32_t start_v, uint32_t prim_cnt) noexcept {
    const PrimInfo &pi = kPrimTbl[prim_type];
    if (pi.is_fan) {
        bs_mem::Vec<uint32_t> idx;
        idx.resize(static_cast<size_t>(prim_cnt) * 3u);
        if (idx.size() < static_cast<size_t>(prim_cnt) * 3u) return false;
        for (uint32_t i = 0u; i < prim_cnt; ++i) {
            idx[i * 3u + 0u] = start_v;
            idx[i * 3u + 1u] = start_v + i + 1u;
            idx[i * 3u + 2u] = start_v + i + 2u;
        }
        bs_buf_id ib{};
        uint32_t ib_off = 0u;
        if (!im.tongs_upload(d, idx.data(), prim_cnt * 12u, ib, ib_off)) return false;
        bs_core_draw_indexed_t di{};
        di.prim_type = BS_CORE_PRIM_TRIANGLE;
        di.index_count = prim_cnt * 3u;
        di.index_type = BS_CORE_INDEX_U32;
        di.ib_byte_offset = ib_off;
        di.instance_count = 1u;
        d.frame_svc->vt->enc_draw_indexed(ctx.enc, ib, &di);
        ctx.has_work = true;
        return true;
    }
    bs_core_draw_t dr{};
    dr.prim_type = pi.core_prim;
    dr.vertex_start = start_v;
    dr.vertex_count = prim_cnt * pi.mul + pi.add;
    dr.instance_count = 1u;
    d.frame_svc->vt->enc_draw(ctx.enc, &dr);
    ctx.has_work = true;
    return true;
}

struct FanIdxIn {
    const void *src;
    bool        is_u32;
    uint32_t    prim_cnt;
};

bool expand_fan_idx(const DrawDeps &d, DrawImpl &im, const FanIdxIn &in,
                    bs_buf_id &out_ib, uint32_t &out_off) noexcept {
    bs_mem::Vec<uint32_t> tri;
    tri.resize(static_cast<size_t>(in.prim_cnt) * 3u);
    if (tri.size() < static_cast<size_t>(in.prim_cnt) * 3u) return false;
    const auto *u16 = static_cast<const uint16_t *>(in.src);
    const auto *u32 = static_cast<const uint32_t *>(in.src);
    uint32_t v0 = in.is_u32 ? u32[0] : u16[0];
    for (uint32_t i = 0u; i < in.prim_cnt; ++i) {
        tri[i * 3u + 0u] = v0;
        tri[i * 3u + 1u] = in.is_u32 ? u32[i + 1u] : u16[i + 1u];
        tri[i * 3u + 2u] = in.is_u32 ? u32[i + 2u] : u16[i + 2u];
    }
    return im.tongs_upload(d, tri.data(), in.prim_cnt * 12u, out_ib, out_off);
}

} // namespace

int DrawEngine::draw_prim(const p_d3d8_wire_draw_req_t &req) noexcept {
    if (req.prim_count == 0u || req.prim_type < 1u || req.prim_type > 6u) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    DevDrawCtx *ctx = impl_ ? impl_->find_or_create_dev(deps_, req.dev_h) : nullptr;
    if (!ctx) return P_D3D8_ERR_INVALID;
    ResolvedDrawState ds{};
    DrawOverride ov{};
    if (!prepare_draw(deps_, *impl_, *ctx, req.prim_type, ov, ds)) return P_D3D8_ERR_INVALID;
    return emit_draw_nonidx(deps_, *impl_, *ctx, req.prim_type, req.start_or_min, req.prim_count)
        ? P_D3D8_OK : P_D3D8_ERR_NOMEM;
}

int DrawEngine::draw_indexed(const p_d3d8_wire_draw_req_t &req) noexcept {
    if (req.prim_count == 0u || req.prim_type < 1u || req.prim_type > 6u) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    DevDrawCtx *ctx = impl_ ? impl_->find_or_create_dev(deps_, req.dev_h) : nullptr;
    if (!ctx || !deps_.res) return P_D3D8_ERR_INVALID;
    ResolvedDrawState ds{};
    DrawOverride ov{};
    if (!prepare_draw(deps_, *impl_, *ctx, req.prim_type, ov, ds)) return P_D3D8_ERR_INVALID;
    BufInfo bi{};
    if (!deps_.res->get_buf_info(req.dev_h, ds.ib_h, bi) || !BS_BUF_ID_IS_VALID(bi.id))
        return P_D3D8_ERR_INVALID;
    bool is_u32 = (bi.format == 102u);
    uint32_t esz = is_u32 ? 4u : 2u;
    const PrimInfo &pi = kPrimTbl[req.prim_type];
    uint32_t icnt = req.prim_count * pi.mul + pi.add;
    bs_buf_id ib = bi.id;
    uint32_t ib_off = req.start_index * esz;
    uint32_t itype = is_u32 ? BS_CORE_INDEX_U32 : BS_CORE_INDEX_U16;
    if (pi.is_fan) {
        bs_mem::Vec<uint8_t> raw;
        raw.resize(static_cast<size_t>(icnt) * esz);
        if (deps_.res->read_buf_cpu(req.dev_h, ds.ib_h, ib_off, raw.data(), icnt * esz) != P_D3D8_OK)
            return P_D3D8_ERR_INVALID;
        FanIdxIn fin{raw.data(), is_u32, req.prim_count};
        if (!expand_fan_idx(deps_, *impl_, fin, ib, ib_off)) return P_D3D8_ERR_NOMEM;
        icnt = req.prim_count * 3u;
        itype = BS_CORE_INDEX_U32;
    }
    bs_core_draw_indexed_t di{};
    di.prim_type = pi.core_prim;
    di.index_count = icnt;
    di.index_type = itype;
    di.ib_byte_offset = ib_off;
    di.instance_count = 1u;
    di.base_vertex = static_cast<int32_t>(ds.base_vtx);
    deps_.frame_svc->vt->enc_draw_indexed(ctx->enc, ib, &di);
    ctx->has_work = true;
    return P_D3D8_OK;
}

int DrawEngine::draw_prim_up(const p_d3d8_wire_draw_up_req_t &req) noexcept {
    if (req.prim_count == 0u || req.prim_type < 1u || req.prim_type > 6u ||
        req.vtx_ptr == 0ull || req.vtx_stride == 0u || req.vtx_bytes == 0u)
        return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    DevDrawCtx *ctx = impl_ ? impl_->find_or_create_dev(deps_, req.dev_h) : nullptr;
    if (!ctx) return P_D3D8_ERR_INVALID;
    DrawOverride ov{};
    ov.vtx0_stride = req.vtx_stride;
    const void *vp = reinterpret_cast<const void *>(static_cast<uintptr_t>(req.vtx_ptr));
    if (!impl_->tongs_upload(deps_, vp, req.vtx_bytes, ov.vtx0_buf, ov.vtx0_off))
        return P_D3D8_ERR_NOMEM;
    ResolvedDrawState ds{};
    if (!prepare_draw(deps_, *impl_, *ctx, req.prim_type, ov, ds)) return P_D3D8_ERR_INVALID;
    return emit_draw_nonidx(deps_, *impl_, *ctx, req.prim_type, 0u, req.prim_count)
        ? P_D3D8_OK : P_D3D8_ERR_NOMEM;
}

int DrawEngine::draw_indexed_up(const p_d3d8_wire_draw_up_req_t &req) noexcept {
    if (req.prim_count == 0u || req.prim_type < 1u || req.prim_type > 6u ||
        req.vtx_ptr == 0ull || req.idx_ptr == 0ull || req.vtx_stride == 0u || req.vtx_bytes == 0u)
        return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    DevDrawCtx *ctx = impl_ ? impl_->find_or_create_dev(deps_, req.dev_h) : nullptr;
    if (!ctx) return P_D3D8_ERR_INVALID;
    DrawOverride ov{};
    ov.vtx0_stride = req.vtx_stride;
    const void *vp = reinterpret_cast<const void *>(static_cast<uintptr_t>(req.vtx_ptr));
    const void *ip = reinterpret_cast<const void *>(static_cast<uintptr_t>(req.idx_ptr));
    if (!impl_->tongs_upload(deps_, vp, req.vtx_bytes, ov.vtx0_buf, ov.vtx0_off))
        return P_D3D8_ERR_NOMEM;
    ResolvedDrawState ds{};
    if (!prepare_draw(deps_, *impl_, *ctx, req.prim_type, ov, ds)) return P_D3D8_ERR_INVALID;
    const PrimInfo &pi = kPrimTbl[req.prim_type];
    bool is_u32 = (req.idx_fmt == 102u);
    uint32_t icnt = req.prim_count * pi.mul + pi.add;
    bs_buf_id ib{};
    uint32_t ib_off = 0u;
    uint32_t itype = is_u32 ? BS_CORE_INDEX_U32 : BS_CORE_INDEX_U16;
    if (pi.is_fan) {
        FanIdxIn fin{ip, is_u32, req.prim_count};
        if (!expand_fan_idx(deps_, *impl_, fin, ib, ib_off)) return P_D3D8_ERR_NOMEM;
        icnt = req.prim_count * 3u;
        itype = BS_CORE_INDEX_U32;
    } else if (!impl_->tongs_upload(deps_, ip, icnt * (is_u32 ? 4u : 2u), ib, ib_off)) {
        return P_D3D8_ERR_NOMEM;
    }
    bs_core_draw_indexed_t di{pi.core_prim, icnt, itype, 0u, 0u, ib_off, 1u, 0, 0u, 0u};
    deps_.frame_svc->vt->enc_draw_indexed(ctx->enc, ib, &di);
    ctx->has_work = true;
    return P_D3D8_OK;
}

void DrawImpl::flush_dev_locked(const DrawDeps &d, DevDrawCtx &ctx) noexcept {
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

int DrawEngine::readback_rt(const p_d3d8_wire_readback_req_t &req) noexcept {
    if (req.dst_ptr == 0ull || req.byte_size == 0u) return P_D3D8_ERR_INVALID;
    LockGuard g(&lock_);
    DevDrawCtx *ctx = impl_ ? impl_->find_or_create_dev(deps_, req.dev_h) : nullptr;
    if (!ctx || !deps_.frame_svc || !deps_.frame_svc->vt || !deps_.frame_svc->vt->readback_texture)
        return P_D3D8_ERR_INVALID;
    impl_->flush_dev_locked(deps_, *ctx);
    if (deps_.sync_svc && deps_.sync_svc->vt && deps_.sync_svc->vt->wait_idle) {
        deps_.sync_svc->vt->wait_idle(deps_.sync_svc->sync, 2000u);
    }
    bs_tex_id src_tex{};
    uint32_t tw = 0u, th = 0u;
    if (req.flags >= 1000u) {
        TexInfo ti{};
        if (!deps_.res || !deps_.res->get_tex_info(req.dev_h, req.flags, ti) || !BS_TEX_ID_IS_VALID(ti.id)) {
            return P_D3D8_ERR_INVALID;
        }
        src_tex = ti.id;
        tw = ti.width;
        th = ti.height;
    } else if (req.flags > 0u) {
        bs_tex_id ds{};
        p_d3d8_wire_pp_t pp{};
        if (!deps_.devs || !deps_.devs->get_implicit_targets(req.dev_h, src_tex, ds, pp) ||
            !BS_TEX_ID_IS_VALID(src_tex)) {
            return P_D3D8_ERR_INVALID;
        }
        tw = pp.bb_width;
        th = pp.bb_height;
    } else {
        PassTargets t{};
        if (!impl_->resolve_targets(deps_, req.dev_h, t)) return P_D3D8_ERR_INVALID;
        src_tex = t.color_tex;
        tw = t.width;
        th = t.height;
    }
    uint32_t w = (req.width > 0u && req.width <= tw) ? req.width : tw;
    uint32_t h = (req.height > 0u && req.height <= th) ? req.height : th;
    uint32_t pitch = req.row_pitch > 0u ? req.row_pitch : (w * 4u);
    void *dst = reinterpret_cast<void *>(static_cast<uintptr_t>(req.dst_ptr));
    int rc = deps_.frame_svc->vt->readback_texture(deps_.frame_svc->cmd, src_tex,
                                                   0u, 0u, 0u, w, h, pitch, dst, req.byte_size);
    return (rc == 0) ? P_D3D8_OK : P_D3D8_ERR_INVALID;
}

void DrawEngine::flush_device(uint32_t dev_h) noexcept {
    LockGuard g(&lock_);
    if (!impl_) return;
    for (size_t i = 0u; i < impl_->devs.size(); ++i) {
        if (impl_->devs[i] && impl_->devs[i]->dev_h == dev_h) {
            impl_->flush_dev_locked(deps_, *impl_->devs[i]);
            return;
        }
    }
}

void DrawEngine::destroy_device_draw(uint32_t dev_h) noexcept {
    LockGuard g(&lock_);
    if (!impl_) return;
    for (size_t i = 0u; i < impl_->patches.size(); ++i) {
        if (impl_->patches[i] && impl_->patches[i]->dev_h == dev_h) impl_->patches[i].reset();
    }
    for (size_t i = 0u; i < impl_->devs.size(); ++i) {
        if (impl_->devs[i] && impl_->devs[i]->dev_h == dev_h) {
            impl_->flush_dev_locked(deps_, *impl_->devs[i]);
            if (impl_->devs[i]->enc && deps_.frame_svc && deps_.frame_svc->vt) {
                deps_.frame_svc->vt->enc_destroy(impl_->devs[i]->enc);
                impl_->devs[i]->enc = nullptr;
            }
            impl_->devs[i].reset();
        }
    }
}

} // namespace d3d8
