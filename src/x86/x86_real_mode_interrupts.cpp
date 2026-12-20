#include "x86_real_mode_interrupts.h"

#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>
#include "x86_eflags_load.h"
#include "x86_flags.h"
#include "x86_memory_access.h"
#include "x86_stack_frame.h"

namespace cerfengine {

CERFENGINE_REGISTER(X86RealModeInterrupts);

namespace {

constexpr uint32_t kWordBytes        = 2u;
constexpr uint32_t kDwordBytes       = 4u;
constexpr uint32_t kFrameSlots       = 3u;
constexpr uint32_t kVectorBytes      = 4u;
constexpr uint32_t kDwordLoadIndex   = 2u;
constexpr uint32_t kWordMask         = 0x0000FFFFu;
constexpr uint32_t kSelectorShift    = 16u;
constexpr uint32_t kClkExternalReal  = 11u + 14u;
constexpr uint32_t kClearedOnEntry   = kX86EflagsIf | kX86EflagsTf | kX86EflagsAc;

}

void X86RealModeInterrupts::OnReady() {
    cpu_         = &engine_.Get<X86Cpu>();
    state_       = cpu_->State();
    memory_      = &engine_.Get<X86MemoryAccess>();
    eflags_load_ = &engine_.Get<X86EflagsLoad>();
    ack_         = engine_.GetSetup().x86_interrupt_ack;
}

void X86RealModeInterrupts::Refuse(const char* what, uint32_t value) {
    engine_.Halt(HaltReason::kUnimplemented, "X86RealModeInterrupts: %s (0x%08X)", what, value);
}

void X86RealModeInterrupts::LoadCodeSegment(uint32_t selector, uint32_t offset) {
    X86Segment& cs = state_->seg[kX86Cs];
    cs.selector    = selector;
    cs.base        = X86RealModeBase(selector);
    state_->lip    = cs.base + offset;
}

void X86RealModeInterrupts::DeliverExternal() {
    X86CpuState& s = *state_;
    if ((s.cr0 & kX86Cr0Pe) != 0u) Refuse("external interrupt delivery through the IDT is not modeled", s.cr0);
    X86StackFrame frame(s.seg[kX86Ss], s.gpr[kX86Esp], memory_);
    if (!frame.PushesFit(kFrameSlots, kWordBytes)) {
        Refuse("interrupt frame push raises #SS, which is not modeled", s.gpr[kX86Esp]);
    }
    if (!frame.PushesDecode(kFrameSlots, kWordBytes)) {
        engine_.Halt(HaltReason::kUnmappedPhysical,
                     "X86RealModeInterrupts: interrupt frame below SS:SP %04X:%08X reaches no device",
                     s.seg[kX86Ss].selector, s.gpr[kX86Esp]);
    }
    const uint32_t vector = ack_.acknowledge(ack_.context);
    const uint32_t              entry  = vector * kVectorBytes;
    if (entry + kVectorBytes - 1u > s.idtr.limit) Refuse("interrupt vector beyond the IDTR limit raises #DF", vector);
    const uint32_t target = X86MemoryAccess::kLoad[kDwordLoadIndex](s.idtr.base + entry, memory_);
    const uint32_t flags  = X86Flags::Current(s);
    frame.Push(flags & kWordMask, kWordBytes);
    frame.Push(s.seg[kX86Cs].selector, kWordBytes);
    frame.Push(cpu_->Eip() & kWordMask, kWordBytes);
    s.gpr[kX86Esp] = frame.EspRegister();
    cpu_->SetEflags(flags & ~kClearedOnEntry);
    LoadCodeSegment(target >> kSelectorShift, target & kWordMask);
    s.guest_cycle_counter += kClkExternalReal;
    cpu_->RefreshCodeMode();
}

void CERFENGINE_CDECL X86RealModeInterrupts::Return(X86RealModeInterrupts* self, uint32_t operand_size) {
    X86CpuState&   s    = *self->state_;
    const uint32_t size = operand_size == kDwordBytes ? kDwordBytes : kWordBytes;
    if ((s.eflags & kX86EflagsVm) != 0u && (s.eflags & kX86EflagsIopl) != kX86EflagsIopl) {
        self->Refuse("IRET in virtual-8086 mode below IOPL 3 raises #GP, which is not modeled", s.eflags);
    }
    X86StackFrame frame(s.seg[kX86Ss], s.gpr[kX86Esp], self->memory_);
    if (!frame.PopsFit(0u, kFrameSlots, size)) {
        self->Refuse("IRET pop raises #SS, which is not modeled", s.gpr[kX86Esp]);
    }
    const uint32_t offset   = frame.Peek(0u, size);
    const uint32_t selector = frame.Peek(size, size) & kWordMask;
    const uint32_t eflags   = self->eflags_load_->RealOrV86Return(frame.Peek(2u * size, size), size);
    frame.Release(kFrameSlots * size);
    s.gpr[kX86Esp] = frame.EspRegister();
    self->LoadCodeSegment(selector, offset);
    self->cpu_->SetEflags(eflags);
    self->cpu_->RefreshCodeMode();
}

}
