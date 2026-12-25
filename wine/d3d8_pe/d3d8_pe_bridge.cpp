/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_bridge.cpp
 * DllMain lifecycle, direct bs_wine_patron_bridge RPC client, and DisplayHook RAII.
 */
#include "d3d8_pe_bridge.hpp"

#include "p_d3d8_wire.h"

namespace d3d8::pe {
namespace {

bs_wine_patron_client_t g_client;

} // namespace

int bridge_ensure_bound() noexcept {
    if (!g_client.cs_inited) {
        bs_wine_patron_init(&g_client);
    }
    if (!g_client.bound) {
        return bs_wine_patron_bind(&g_client, P_D3D8_CAP_GUEST_RPC);
    }
    return BS_WPB_OK;
}

int bridge_call(const BridgeCall &req) noexcept {
    int rc = bridge_ensure_bound();
    if (rc != BS_WPB_OK) return rc;
    return bs_wine_patron_call(&g_client, req.sub_op, req.in_buf, req.in_len,
                               req.out_buf, req.out_cap, req.out_len, req.ptr_mask);
}

int bridge_batch_push(uint32_t sub_op, const void *payload, uint32_t bytes) noexcept {
    int rc = bridge_ensure_bound();
    if (rc != BS_WPB_OK) return rc;
    return bs_wine_patron_batch_push(&g_client, sub_op, payload, bytes);
}

int bridge_batch_flush() noexcept {
    if (!g_client.cs_inited || !g_client.bound) return BS_WPB_OK;
    return bs_wine_patron_batch_flush(&g_client);
}

DisplayHook::~DisplayHook() noexcept {
    detach();
}

bool DisplayHook::attach(const bs_wpb_display_desc_t &desc) noexcept {
    detach();
    disp_ = bs_wpb_display_create(&desc);
    return disp_ != nullptr;
}

void DisplayHook::resize(HWND hwnd, uint32_t width, uint32_t height,
                         uint32_t disable_vsync) noexcept {
    if (disp_) {
        bs_wpb_display_resize(disp_, hwnd, width, height, disable_vsync);
    }
}

void DisplayHook::present(HWND override_hwnd) noexcept {
    if (disp_) {
        bs_wpb_display_present(disp_, override_hwnd);
    }
}

void DisplayHook::detach() noexcept {
    if (disp_) {
        bs_wpb_display_destroy(disp_);
        disp_ = nullptr;
    }
}

} // namespace d3d8::pe

extern "C" BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        bs_wine_patron_init(&d3d8::pe::g_client);
    } else if (reason == DLL_PROCESS_DETACH) {
        bs_wine_patron_shutdown(&d3d8::pe::g_client, reserved != nullptr ? 1 : 0);
    }
    return TRUE;
}
