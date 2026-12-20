#include "x86_cpu_identification.h"

#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>

namespace cerfengine {

CERFENGINE_REGISTER(X86CpuIdentification);

namespace {

constexpr uint32_t kLeafVendor  = 0u;
constexpr uint32_t kLeafVersion = 1u;

}

void X86CpuIdentification::OnReady() {
    state_    = engine_.Get<X86Cpu>().State();
    features_ = engine_.GetSetup().x86;
}

void CERFENGINE_CDECL X86CpuIdentification::Cpuid(X86CpuIdentification* self) {
    uint32_t*          r    = self->state_->gpr;
    const X86Features& f    = self->features_;
    const uint32_t     leaf = r[kX86Eax];
    if (leaf > f.cpuid_max_leaf) {
        r[kX86Eax] = r[kX86Ebx] = r[kX86Ecx] = r[kX86Edx] = 0u;
        return;
    }
    if (leaf == kLeafVendor) {
        r[kX86Eax] = f.cpuid_max_leaf;
        r[kX86Ebx] = f.cpuid_vendor_ebx;
        r[kX86Edx] = f.cpuid_vendor_edx;
        r[kX86Ecx] = f.cpuid_vendor_ecx;
        return;
    }
    if (leaf == kLeafVersion) {
        r[kX86Eax] = f.reset_edx;
        r[kX86Ebx] = r[kX86Ecx] = 0u;
        r[kX86Edx] = f.cpuid_features;
        return;
    }
    self->engine_.Halt(HaltReason::kUnimplemented, "X86CpuIdentification: CPUID leaf %u is not modeled", leaf);
}

}
