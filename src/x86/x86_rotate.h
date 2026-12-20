#pragma once

#include <cstdint>

#include <cerfengine/calling_convention.h>
#include <cerfengine/x86/x86_cpu_state.h>

namespace cerfengine {

enum X86RotateOp : uint32_t { kX86Rol, kX86Ror, kX86Rcl, kX86Rcr };

struct X86Rotate {
    static constexpr uint32_t kCountMask  = 0x1Fu;
    static constexpr uint32_t kOpShift    = 8u;
    static constexpr uint32_t kWidthShift = 16u;

    static uint32_t CERFENGINE_CDECL Value(X86CpuState* s, uint32_t value, uint32_t count_op_width);
    static void CERFENGINE_CDECL     CommitFlags(X86CpuState* s, uint32_t value, uint32_t count_op_width);

private:
    static uint32_t Run(const X86CpuState& s, uint32_t value, uint32_t count_op_width, uint32_t* eflags);
};

}
