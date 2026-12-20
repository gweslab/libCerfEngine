#include "x86_eflags_load.h"

#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>

#include "x86_flags.h"

namespace cerfengine {

CERFENGINE_REGISTER(X86EflagsLoad);

namespace {

constexpr uint32_t kFlagsWordMask     = 0x0000FFFFu;
constexpr uint32_t kKeptByPop         = kX86EflagsVm | kX86EflagsRf | kX86EflagsVif | kX86EflagsVip;
constexpr uint32_t kKeptByReturn      = kX86EflagsVm | kX86EflagsVif | kX86EflagsVip;

}

void X86EflagsLoad::OnReady() { cpu_ = &engine_.Get<X86Cpu>(); }

uint32_t X86EflagsLoad::Checked(uint32_t image, uint32_t writable, const char* who) {
    const X86CpuState& s     = *cpu_->State();
    const uint32_t     value = (X86Flags::Current(s) & ~writable) | (image & writable);
    if ((value & kX86EflagsTf) != 0u) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86EflagsLoad: %s loads EFLAGS 0x%08X with TF set; single-step traps are not modeled", who, value);
    }
    if ((value & kX86EflagsRf) != 0u) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86EflagsLoad: %s loads EFLAGS 0x%08X with RF set; debug faults are not modeled", who, value);
    }
    if ((value & kX86EflagsAc) != 0u && (s.cr0 & kX86Cr0Am) != 0u) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86EflagsLoad: %s loads EFLAGS 0x%08X with AC set and CR0.AM set; alignment checks are not "
                     "modeled",
                     who, value);
    }
    return value;
}

uint32_t X86EflagsLoad::PrivilegeWritable(uint32_t writable, uint32_t width, uint32_t cpl) const {
    const uint32_t iopl = (cpu_->State()->eflags & kX86EflagsIopl) >> kX86EflagsIoplShift;
    if (width == 2u) writable &= kFlagsWordMask;
    if (cpl != 0u) writable &= ~kX86EflagsIopl;
    if (cpl > iopl) writable &= ~kX86EflagsIf;
    return writable;
}

uint32_t X86EflagsLoad::RealOrV86Return(uint32_t image, uint32_t width) {
    uint32_t writable = kX86EflagsDefined & ~kKeptByReturn;
    if ((cpu_->State()->eflags & kX86EflagsVm) != 0u) writable &= ~kX86EflagsIopl;
    if (width == 2u) writable &= kFlagsWordMask;
    return Checked(image, writable, "IRET");
}

uint32_t X86EflagsLoad::ProtectedReturn(uint32_t image, uint32_t width, uint32_t cpl) {
    return Checked(image, PrivilegeWritable(kX86EflagsDefined & ~kKeptByReturn, width, cpl), "IRET");
}

uint32_t X86EflagsLoad::V86Entry(uint32_t image) { return Checked(image, kX86EflagsDefined, "IRET to virtual-8086 mode"); }

void CERFENGINE_CDECL X86EflagsLoad::Pop(X86EflagsLoad* self, uint32_t image, uint32_t width) {
    X86Cpu& cpu = *self->cpu_;
    cpu.SetEflags(self->Checked(image, self->PrivilegeWritable(kX86EflagsDefined & ~kKeptByPop, width, cpu.Cpl()), "POPF"));
}

}
