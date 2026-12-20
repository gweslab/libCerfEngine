#include "x86_control_registers.h"

#include <cerfengine/x86/x86_cpu.h>

namespace cerfengine {

CERFENGINE_REGISTER(X86ControlRegisters);

namespace {

constexpr uint32_t kCr0Mp      = 1u << 1;
constexpr uint32_t kCr0Em      = 1u << 2;
constexpr uint32_t kCr0Ne      = 1u << 5;
constexpr uint32_t kCr0Wp      = 1u << 16;
constexpr uint32_t kCr0Defined = kX86Cr0Pe | kCr0Mp | kCr0Em | kX86Cr0Ts | kCr0Ne | kCr0Wp | kX86Cr0Am | kX86Cr0Nw |
                                 kX86Cr0Cd | kX86Cr0Pg;
constexpr uint32_t kCr4Defined = 0x0000005Fu;

}

void X86ControlRegisters::OnReady() { cpu_ = &engine_.Get<X86Cpu>(); }

void CERFENGINE_CDECL X86ControlRegisters::Write(X86ControlRegisters* self, uint32_t cr, uint32_t value) {
    X86CpuState& s = *self->cpu_->State();
    switch (cr) {
    case 0:
        self->WriteCr0(value);
        return;
    case 2:
        s.cr2 = value;
        return;
    case 3:
        s.cr3 = value;
        return;
    default:
        self->WriteCr4(value);
        return;
    }
}

void X86ControlRegisters::WriteCr0(uint32_t value) {
    if ((value & kX86Cr0Pg) != 0u && (value & kX86Cr0Pe) == 0u) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86ControlRegisters: CR0 write 0x%08X sets PG with PE clear and raises #GP, whose delivery is "
                     "not modeled",
                     value);
    }
    if ((value & kX86Cr0Nw) != 0u && (value & kX86Cr0Cd) == 0u) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86ControlRegisters: CR0 write 0x%08X sets NW with CD clear and raises #GP, whose delivery is "
                     "not modeled",
                     value);
    }
    if ((value & kX86Cr0Pg) != 0u) {
        engine_.Halt(HaltReason::kUnimplemented, "X86ControlRegisters: CR0 write 0x%08X enables paging, which is not modeled",
                     value);
    }
    X86CpuState& s = *cpu_->State();
    s.cr0          = (s.cr0 & ~kCr0Defined) | (value & kCr0Defined);
    if (cpu_->LineFillsEnabled()) s.cache_may_hold_lines = 1u;
    cpu_->RefreshCodeMode();
}

void X86ControlRegisters::WriteCr4(uint32_t value) {
    if ((value & ~kCr4Defined) != 0u) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86ControlRegisters: CR4 write 0x%08X sets a reserved bit and raises #GP, whose delivery is not "
                     "modeled",
                     value);
    }
    if (value != 0u) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86ControlRegisters: CR4 write 0x%08X enables an extension that is not modeled", value);
    }
    cpu_->State()->cr4 = value;
}

}
