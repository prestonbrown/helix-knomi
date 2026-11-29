// SPDX-License-Identifier: GPL-3.0-or-later
//
// A one-value mailbox between a producer thread and the UI loop. The producer overwrites
// the value; the consumer takes it once. Intermediate values are dropped, which is right
// for state the UI only needs the newest of.
#pragma once

#include <mutex>

namespace knomi {

template <typename T>
class LatestSlot {
public:
    void set(const T& v) {
        std::lock_guard<std::mutex> lock(mu_);
        value_ = v;
        fresh_ = true;
    }

    // True and fills `out` when set() ran since the last take().
    bool take(T& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (!fresh_) return false;
        out = value_;
        fresh_ = false;
        return true;
    }

private:
    std::mutex mu_;
    T value_{};
    bool fresh_ = false;
};

}  // namespace knomi
