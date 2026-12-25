/*
 * d3d8.patron/wine/d3d8_pe/d3d8_pe_bridge.hpp
 * Direct SDK Wine Guest RPC and Display/Input bridge wrapper for 32-bit d3d8.dll.
 */
#ifndef D3D8_PE_BRIDGE_HPP
#define D3D8_PE_BRIDGE_HPP

#include <d3d8.h>
#include "bs_wine_patron_bridge.h"
#include "bs_wine_patron_display.h"

#include <cstdint>

namespace d3d8::pe {

struct BridgeCall {
    uint32_t    sub_op;
    const void *in_buf;
    uint32_t    in_len;
    void       *out_buf;
    uint32_t    out_cap;
    uint32_t   *out_len;
    uint32_t    ptr_mask;
};

int bridge_ensure_bound() noexcept;
int bridge_call(const BridgeCall &req) noexcept;
int bridge_batch_push(uint32_t sub_op, const void *payload, uint32_t bytes) noexcept;
int bridge_batch_flush() noexcept;

class DisplayHook final {
public:
    DisplayHook() noexcept : disp_(nullptr) {}
    ~DisplayHook() noexcept;

    DisplayHook(const DisplayHook &) = delete;
    DisplayHook &operator=(const DisplayHook &) = delete;

    bool attach(const bs_wpb_display_desc_t &desc) noexcept;
    void resize(HWND hwnd, uint32_t width, uint32_t height, uint32_t disable_vsync) noexcept;
    void present(HWND override_hwnd) noexcept;
    void detach() noexcept;

private:
    bs_wpb_display_t *disp_;
};

} // namespace d3d8::pe

#endif /* D3D8_PE_BRIDGE_HPP */
