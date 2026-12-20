#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/x86/x86_cpu_state.h>

namespace cerfengine {

struct X86Divide {
    static constexpr uint32_t kDone        = 0u;
    static constexpr uint32_t kDivideError = 1u;

    static uint32_t CERFENGINE_CDECL Unsigned(X86CpuState* s, uint32_t divisor, uint32_t width);
};

}
