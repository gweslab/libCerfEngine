#pragma once

#include <cstdint>

namespace cerfengine {

template <typename CpuState>
uint64_t ExtendCycleCounter(CpuState& state) {
    const uint32_t c = state.guest_cycle_counter;
    if (c < state.guest_cycle_folded) ++state.guest_cycle_hi;
    state.guest_cycle_folded = c;
    return (static_cast<uint64_t>(state.guest_cycle_hi) << 32) | c;
}

}
