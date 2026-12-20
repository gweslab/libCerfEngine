#include "x86_model_specific_registers.h"

#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>

namespace cerfengine {

CERFENGINE_REGISTER(X86ModelSpecificRegisters);

namespace {

constexpr uint32_t kMsrTr1          = 0x02u;
constexpr uint32_t kMsrTr12         = 0x0Eu;
constexpr uint32_t kMsrTsc          = 0x10u;
constexpr uint32_t kMsrLastDefined  = 0x13u;
constexpr uint32_t kMsrHighAlias    = 0x80000000u;
constexpr uint32_t kReservedNumbers[] = {0x03u, 0x0Au, 0x0Fu};

constexpr uint32_t kTr1Implemented     = 0x00003FFFu;
constexpr uint32_t kTr1ParityError     = 0x00000001u;
constexpr uint32_t kTr1ParityReversal  = 0x00003FFCu;
constexpr uint32_t kTr12Implemented    = 0x0038034Fu;
constexpr uint32_t kTr12Tracing        = 0x00000002u;
constexpr uint32_t kWriteOnlyReadShift = 1u;

}

void X86ModelSpecificRegisters::OnReady() { cpu_ = &engine_.Get<X86Cpu>(); }

void X86ModelSpecificRegisters::Unmodeled(const char* access, uint32_t msr, const char* why) const {
    engine_.Halt(HaltReason::kUnimplemented, "X86ModelSpecificRegisters: %s of MSR 0x%08X %s", access, msr, why);
}

void X86ModelSpecificRegisters::CheckNumber(const char* access, uint32_t msr) const {
    if (msr >= kMsrHighAlias) {
        Unmodeled(access, msr, "is in the alias range of Pentium erratum 33, which this stepping is not known to have");
    }
    bool reserved = msr > kMsrLastDefined;
    for (const uint32_t number : kReservedNumbers) reserved = reserved || msr == number;
    if (reserved) Unmodeled(access, msr, "raises #GP(0), whose delivery is not modeled");
}

void CERFENGINE_CDECL X86ModelSpecificRegisters::Read(X86ModelSpecificRegisters* self) {
    X86CpuState&   s   = *self->cpu_->State();
    const uint32_t msr = s.gpr[kX86Ecx];
    self->CheckNumber("RDMSR", msr);
    const uint32_t write_only = msr << kWriteOnlyReadShift;
    if (msr == kMsrTr1) {
        s.gpr[kX86Eax] = write_only | (s.msr_tr1 & kTr1ParityError);
        s.gpr[kX86Edx] = 0u;
        return;
    }
    if (msr == kMsrTr12) {
        s.gpr[kX86Eax] = write_only;
        s.gpr[kX86Edx] = 0u;
        return;
    }
    if (msr == kMsrTsc) {
        const uint64_t tsc = self->cpu_->TimeStampCounter();
        s.gpr[kX86Eax]     = static_cast<uint32_t>(tsc);
        s.gpr[kX86Edx]     = static_cast<uint32_t>(tsc >> 32);
        return;
    }
    self->Unmodeled("RDMSR", msr, "is not modeled");
}

void X86ModelSpecificRegisters::WriteTr1(uint32_t value) {
    const uint32_t stored = value & kTr1Implemented;
    if ((stored & kTr1ParityReversal) != 0u) Unmodeled("WRMSR", kMsrTr1, "reverses parity, which is not modeled");
    cpu_->State()->msr_tr1 = stored;
}

void X86ModelSpecificRegisters::WriteTr12(uint32_t value) {
    const uint32_t stored = value & kTr12Implemented;
    if ((stored & kTr12Tracing) != 0u) Unmodeled("WRMSR", kMsrTr12, "enables branch trace special cycles, which are not modeled");
    X86CpuState& s = *cpu_->State();
    s.msr_tr12     = stored;
    if (cpu_->LineFillsEnabled()) s.cache_may_hold_lines = 1u;
}

void CERFENGINE_CDECL X86ModelSpecificRegisters::Write(X86ModelSpecificRegisters* self) {
    const X86CpuState& s   = *self->cpu_->State();
    const uint32_t     msr = s.gpr[kX86Ecx];
    self->CheckNumber("WRMSR", msr);
    if (msr == kMsrTr1) {
        self->WriteTr1(s.gpr[kX86Eax]);
        return;
    }
    if (msr == kMsrTr12) {
        self->WriteTr12(s.gpr[kX86Eax]);
        return;
    }
    if (msr == kMsrTsc) {
        self->cpu_->SetTimeStampCounter((static_cast<uint64_t>(s.gpr[kX86Edx]) << 32) | s.gpr[kX86Eax]);
        return;
    }
    self->Unmodeled("WRMSR", msr, "is not modeled");
}

}
