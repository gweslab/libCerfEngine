#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/x86/x86_cpu_state.h>

namespace cerfengine {

struct X86Multiply {
    static void CERFENGINE_CDECL Unsigned(X86CpuState* s, uint32_t multiplier, uint32_t width);
};

}
