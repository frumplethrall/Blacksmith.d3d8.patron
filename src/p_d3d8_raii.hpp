/*
 * d3d8.patron/src/p_d3d8_raii.hpp
 * Freestanding C++20 RAII ownership helpers strictly over Bellows primitives.
 */
#ifndef P_D3D8_RAII_HPP
#define P_D3D8_RAII_HPP

#include "bs_bellows_lock.h"

namespace d3d8 {

class NonCopyable {
protected:
    constexpr NonCopyable() noexcept = default;
    ~NonCopyable() noexcept = default;

public:
    NonCopyable(const NonCopyable &) = delete;
    NonCopyable &operator=(const NonCopyable &) = delete;
    NonCopyable(NonCopyable &&) = delete;
    NonCopyable &operator=(NonCopyable &&) = delete;
};

class LockGuard final : NonCopyable {
public:
    explicit LockGuard(bs_lock_t *lock) noexcept : lock_(lock) {
        if (lock_) {
            bs_lock_lock(lock_);
        }
    }

    ~LockGuard() noexcept {
        if (lock_) {
            bs_lock_unlock(lock_);
        }
    }

private:
    bs_lock_t *lock_;
};

} // namespace d3d8

#endif /* P_D3D8_RAII_HPP */
