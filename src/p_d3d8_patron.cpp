/*
 * d3d8.patron/src/p_d3d8_patron.cpp
 * Encapsulated C++20 Direct3D 8 Patron lifecycle and Forge capability desk.
 */
#include "p_d3d8_contract.h"
#include "p_d3d8_caps.hpp"
#include "p_d3d8_device.hpp"
#include "p_d3d8_draw.hpp"
#include "p_d3d8_resources.hpp"
#include "p_d3d8_rpc.hpp"
#include "p_d3d8_shaders.hpp"
#include "p_d3d8_state.hpp"

#include "bs_bellows_mem_cpp.hpp"
#include "bs_forge_runtime_contract.h"
#include "bs_forge_temper_contract.h"

#include <cstddef>

struct p_d3d8_ctx {
    bs_mem::Unique<d3d8::CapsOracle>  caps;
    bs_mem::Unique<d3d8::DeviceMgr>   devs;
    bs_mem::Unique<d3d8::ResourceMgr> res;
    bs_mem::Unique<d3d8::ShaderMgr>   shaders;
    bs_mem::Unique<d3d8::StateMgr>    state;
    bs_mem::Unique<d3d8::DrawEngine>  draw;
    bs_mem::Unique<d3d8::RpcRouter>   rpc;
    p_d3d8_service_v1_t               pub_svc;
};

namespace {

int svc_ping(const p_d3d8_ctx_t *ctx, const p_d3d8_wire_ping_req_t *req,
             p_d3d8_wire_ping_rep_t *out_rep) {
    if (!ctx || !ctx->rpc) return BS_FORGE_ERR_INVALID;
    return ctx->rpc->handle_ping(req, out_rep);
}

int register_cap(const bs_forge_services_v1_t *svc, uint32_t domain, const char *cap_name,
                 uint32_t abi_ver, void *service_ptr) noexcept {
    if (!svc || !svc->register_capability) return BS_FORGE_ERR_INVALID;
    bs_cap_desc_v1_t desc;
    bs_mem::zero_obj(desc);
    desc.size = static_cast<uint32_t>(sizeof(desc));
    desc.domain = domain;
    desc.cap_name = cap_name;
    desc.provider_name = "d3d8.0.3";
    desc.impl_version = BS_CAP_VERSION(0u, 3u, 0u);
    desc.priority = BS_CAP_PRIO_DROPIN;
    desc.abi_version = abi_ver;
    desc.service_ptr = service_ptr;
    return svc->register_capability(svc->host_ctx, svc->self_service_id, &desc);
}

bs_forge_services_v1_t copy_forge_services(const bs_forge_services_v1_t *svc) noexcept {
    bs_forge_services_v1_t out{};
    bs_mem::zero_obj(out);
    if (svc && svc->size > 0u) {
        uint32_t n = svc->size < static_cast<uint32_t>(sizeof(out))
            ? svc->size : static_cast<uint32_t>(sizeof(out));
        bs_mem_copy(nullptr, &out, sizeof(out), svc, n);
    }
    return out;
}

void announce_active_patron(const bs_forge_window_service_v1_t *win) noexcept {
    constexpr size_t kMinSz = offsetof(bs_forge_window_service_v1_t, set_active_patron) +
                              sizeof(win->set_active_patron);
    if (win && win->size >= kMinSz && win->set_active_patron) {
        win->set_active_patron(win->ctx, "d3d8", "0.3.0.2");
    }
}

void on_pre_flush(void *ctx, uint32_t dev_h) noexcept {
    if (!ctx) return;
    auto *h = static_cast<p_d3d8_ctx *>(ctx);
    if (h->draw) h->draw->flush_device(dev_h);
}

void on_dev_reset(void *ctx, uint32_t dev_h) noexcept {
    if (!ctx) return;
    auto *h = static_cast<p_d3d8_ctx *>(ctx);
    if (h->res) h->res->unpin_device_targets(dev_h);
}

void on_dev_destroy(void *ctx, uint32_t dev_h) noexcept {
    if (!ctx) return;
    auto *h = static_cast<p_d3d8_ctx *>(ctx);
    if (h->draw) h->draw->destroy_device_draw(dev_h);
    if (h->state) h->state->destroy_device_state(dev_h);
    if (h->shaders) h->shaders->destroy_device_shaders(dev_h);
    if (h->res) h->res->destroy_device_resources(dev_h);
}

int d3d8_init(const bs_forge_services_v1_t *svc, void **out_ctx) {
    if (!svc || !out_ctx) return BS_FORGE_ERR_INVALID;
    auto host = bs_mem::make_unique<p_d3d8_ctx>();
    if (!host) return BS_FORGE_ERR_NOMEM;

    const bs_forge_temper_service_v1_t *tsvc = bs_forge_lookup_temper_v1(svc);
    const bs_temper_profile_t *temper = tsvc ? tsvc->profile : nullptr;
    const bs_forge_window_service_v1_t *win = bs_forge_lookup_window_v1(svc);

    d3d8::CapsDeps caps_deps{temper, win};
    host->caps = bs_mem::make_unique<d3d8::CapsOracle>(caps_deps);
    if (!host->caps) return BS_FORGE_ERR_NOMEM;

    const bs_forge_resource_service_v1_t *rsvc = bs_forge_lookup_resource_v1(svc);
    const bs_forge_frame_service_v1_t *fsvc = bs_forge_lookup_frame_v1(svc);
    const bs_forge_display_service_v1_t *dsvc = bs_forge_lookup_display_v1(svc);
    const bs_forge_sync_service_v1_t *ssvc = bs_forge_lookup_sync_v1(svc);
    d3d8::DeviceDeps dev_deps{rsvc, fsvc, dsvc, ssvc, win, host->caps.get()};
    host->devs = bs_mem::make_unique<d3d8::DeviceMgr>(dev_deps);
    if (!host->devs) return BS_FORGE_ERR_NOMEM;

    d3d8::ResourceDeps res_deps{rsvc, fsvc, dsvc, ssvc, host->devs.get()};
    host->res = bs_mem::make_unique<d3d8::ResourceMgr>(res_deps);
    if (!host->res) return BS_FORGE_ERR_NOMEM;

    d3d8::ShaderDeps sh_deps{bs_forge_lookup_shader_v1(svc), ssvc, host->devs.get()};
    host->shaders = bs_mem::make_unique<d3d8::ShaderMgr>(sh_deps);
    if (!host->shaders) return BS_FORGE_ERR_NOMEM;

    d3d8::StateDeps st_deps{host->devs.get()};
    host->state = bs_mem::make_unique<d3d8::StateMgr>(st_deps);
    if (!host->state) return BS_FORGE_ERR_NOMEM;

    d3d8::DrawDeps dr_deps{copy_forge_services(svc), bs_forge_lookup_pso_v1(svc), fsvc, rsvc,
                           dsvc, ssvc, host->devs.get(), host->res.get(), host->shaders.get(),
                           host->state.get()};
    host->draw = bs_mem::make_unique<d3d8::DrawEngine>(dr_deps);
    if (!host->draw) return BS_FORGE_ERR_NOMEM;
    host->devs->set_destroy_hook(&on_dev_destroy, host.get());
    host->devs->set_pre_present_hook(&on_pre_flush, host.get());
    host->devs->set_reset_hook(&on_dev_reset, host.get());
    host->res->set_pre_copy_hook(&on_pre_flush, host.get());

    uint64_t vram = temper ? temper->win_gpu.effective_vram_bytes : 0ull;
    d3d8::RpcDeps rpc_deps{vram, host->caps.get(), host->devs.get(), host->res.get(),
                           host->shaders.get(), host->state.get(), host->draw.get()};
    host->rpc = bs_mem::make_unique<d3d8::RpcRouter>(rpc_deps);
    if (!host->rpc) return BS_FORGE_ERR_NOMEM;

    bs_mem::zero_obj(host->pub_svc);
    host->pub_svc.size = static_cast<uint32_t>(sizeof(host->pub_svc));
    host->pub_svc.abi_version = P_D3D8_ABI_V1;
    host->pub_svc.ctx = host.get();
    host->pub_svc.ping = &svc_ping;

    int rc = register_cap(svc, BS_CAP_DOMAIN_DRIVER, P_D3D8_CAP_DRIVER,
                          P_D3D8_ABI_V1, &host->pub_svc);
    if (rc != BS_FORGE_OK) return rc;

    auto *rpc_ptr = const_cast<bs_guest_rpc_service_v1_t *>(host->rpc->service());
    rc = register_cap(svc, BS_CAP_DOMAIN_FEATURE, P_D3D8_CAP_GUEST_RPC,
                      BS_GUEST_RPC_ABI_V1, rpc_ptr);
    if (rc != BS_FORGE_OK) return rc;

    announce_active_patron(win);
    *out_ctx = host.release();
    return BS_FORGE_OK;
}

void d3d8_shutdown(void *ctx) {
    bs_mem::destroy(static_cast<p_d3d8_ctx *>(ctx));
}

void *d3d8_query_service(void *ctx, const char *service_name) {
    if (!ctx || !service_name) return nullptr;
    if (bs_mem::StrView(service_name) == P_D3D8_SERVICE_NAME) {
        return &static_cast<p_d3d8_ctx *>(ctx)->pub_svc;
    }
    return nullptr;
}

constexpr bs_forge_services_contract_v1_t kD3d8Contract = {
    static_cast<uint32_t>(sizeof(bs_forge_services_contract_v1_t)),
    BS_FORGE_ABI_VERSION, 0u, P_D3D8_SERVICE_NAME,
    &d3d8_init, &d3d8_shutdown, nullptr, nullptr, &d3d8_query_service,
    BS_FORGE_PRIO_NORMAL, 0u, "Blacksmith Direct3D 8 Patron",
};

} // namespace

extern "C" const bs_forge_services_contract_v1_t *p_d3d8_get_contract_v1(void) {
    return &kD3d8Contract;
}
