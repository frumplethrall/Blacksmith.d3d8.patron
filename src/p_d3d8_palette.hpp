/*
 * d3d8.patron/src/p_d3d8_palette.hpp
 * Encapsulated per-device 256-entry 8-bit texture palette bank over Bellows.
 */
#ifndef P_D3D8_PALETTE_HPP
#define P_D3D8_PALETTE_HPP

#include "bs_bellows_mem_cpp.hpp"
#include "p_d3d8_raii.hpp"
#include "p_d3d8_wire.h"
#include <cstdint>

namespace d3d8 {

class PaletteBank final : NonCopyable {
public:
    PaletteBank() noexcept = default;
    void clear() noexcept { banks_.clear(); }

    int set(uint32_t dev_h, uint32_t idx, const uint32_t entries[256]) noexcept {
        if (idx >= 256u) return P_D3D8_ERR_INVALID;
        DevBank *b = find(dev_h, true);
        if (!b) return P_D3D8_ERR_NOMEM;
        if (idx >= b->slots.size()) b->slots.resize(idx + 1u);
        if (idx >= b->slots.size()) return P_D3D8_ERR_NOMEM;
        b->slots[idx].valid = true;
        bs_mem_copy(nullptr, b->slots[idx].entries, sizeof(b->slots[idx].entries),
                    entries, sizeof(b->slots[idx].entries));
        return P_D3D8_OK;
    }

    int get(uint32_t dev_h, uint32_t idx, uint32_t out[256]) const noexcept {
        if (idx >= 256u) return P_D3D8_ERR_INVALID;
        const DevBank *b = find_const(dev_h);
        if (!b || idx >= b->slots.size() || !b->slots[idx].valid) return P_D3D8_ERR_INVALID;
        bs_mem_copy(nullptr, out, sizeof(b->slots[idx].entries),
                    b->slots[idx].entries, sizeof(b->slots[idx].entries));
        return P_D3D8_OK;
    }

    int bind(uint32_t dev_h, uint32_t idx, bool do_set, uint32_t &out_cur) noexcept {
        DevBank *b = find(dev_h, do_set);
        if (do_set) {
            if (idx >= 256u || !b) return P_D3D8_ERR_INVALID;
            b->current_idx = idx;
        }
        out_cur = b ? b->current_idx : 0u;
        return P_D3D8_OK;
    }

    const uint32_t *active_entries(uint32_t dev_h) const noexcept {
        const DevBank *b = find_const(dev_h);
        if (!b || b->current_idx >= b->slots.size() || !b->slots[b->current_idx].valid) return nullptr;
        return b->slots[b->current_idx].entries;
    }

    void erase_device(uint32_t dev_h) noexcept {
        for (size_t i = 0u; i < banks_.size(); ) {
            if (banks_[i] && banks_[i]->dev_h == dev_h) {
                banks_[i] = static_cast<bs_mem::Unique<DevBank> &&>(banks_[banks_.size() - 1u]);
                banks_.pop_back();
            } else {
                ++i;
            }
        }
    }

private:
    struct Slot {
        bool valid;
        uint32_t entries[256];
    };
    struct DevBank {
        uint32_t dev_h;
        uint32_t current_idx;
        bs_mem::Vec<Slot> slots;
    };

    const DevBank *find_const(uint32_t dev_h) const noexcept {
        for (const auto &b : banks_)
            if (b && b->dev_h == dev_h) return b.get();
        return nullptr;
    }

    DevBank *find(uint32_t dev_h, bool create) noexcept {
        for (auto &b : banks_)
            if (b && b->dev_h == dev_h) return b.get();
        if (!create) return nullptr;
        auto nb = bs_mem::make_unique<DevBank>();
        if (!nb) return nullptr;
        nb->dev_h = dev_h;
        nb->current_idx = 0u;
        DevBank *ptr = nb.get();
        size_t prev = banks_.size();
        banks_.push_back(static_cast<bs_mem::Unique<DevBank> &&>(nb));
        return (banks_.size() > prev) ? ptr : nullptr;
    }

    bs_mem::Vec<bs_mem::Unique<DevBank>> banks_;
};
} // namespace d3d8
#endif
