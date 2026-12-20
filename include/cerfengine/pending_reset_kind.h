#pragma once

#include <atomic>

namespace cerfengine {

template <typename Kind>
class PendingResetKind {
public:
    explicit PendingResetKind(Kind fallback) : fallback_(fallback), kind_(fallback) {}

    void Set(Kind kind) { kind_.store(kind, std::memory_order_release); }
    Kind Take() { return kind_.exchange(fallback_, std::memory_order_acq_rel); }
    Kind Get() const { return kind_.load(std::memory_order_acquire); }

private:
    Kind              fallback_;
    std::atomic<Kind> kind_;
};

}
