#include "x86_far_return.h"

#include <cerfengine/x86/x86_cpu.h>

#include "x86_eflags_load.h"
#include "x86_memory_access.h"
#include "x86_stack_frame.h"
#include "x86_task_state.h"

namespace cerfengine {

CERFENGINE_REGISTER(X86FarReturn);

namespace {

using Loader = X86SegmentLoader;

constexpr uint32_t kLengthMask   = 0xFu;
constexpr uint32_t kChargedMask  = 0xFFu;
constexpr uint32_t kReleaseMask  = 0xFFFFu;
constexpr uint32_t kSp16Mask     = 0x0000FFFFu;
constexpr uint32_t kReturnSlots  = 2u;
constexpr uint32_t kIretSlots    = 3u;
constexpr uint32_t kStackSlots   = 2u;
constexpr uint32_t kDwordBytes   = 4u;
constexpr uint32_t kV86Slots     = 9u;
constexpr uint32_t kV86EspAt     = 12u;
constexpr uint32_t kV86SegmentAt = 16u;
constexpr uint32_t kDplMask      = 3u;
constexpr uint32_t kClkRetOuter  = 23u;
constexpr uint32_t kClkIretSame  = 10u;
constexpr uint32_t kClkIretOuter = 27u;
constexpr uint32_t kClkIretTask  = 10u;

constexpr X86SegReg kDataSegments[] = {kX86Es, kX86Fs, kX86Gs, kX86Ds};
constexpr X86SegReg kV86Segments[]  = {kX86Ss, kX86Es, kX86Ds, kX86Fs, kX86Gs};
constexpr uint32_t  kV86SegmentCount = sizeof(kV86Segments) / sizeof(kV86Segments[0]);

}

void X86FarReturn::OnReady() {
    cpu_         = &engine_.Get<X86Cpu>();
    mem_         = &engine_.Get<X86MemoryAccess>();
    loader_      = &engine_.Get<X86SegmentLoader>();
    eflags_load_ = &engine_.Get<X86EflagsLoad>();
    tasks_       = &engine_.Get<X86TaskState>();
}

void X86FarReturn::Fault(const char* exception, uint32_t selector, const char* why) const {
    engine_.Halt(HaltReason::kUnimplemented,
                 "X86FarReturn: far return to selector 0x%04X raises %s (%s), whose delivery is not modeled", selector,
                 exception, why);
}

X86FarReturn::Request X86FarReturn::Decode(uint32_t flags) const {
    const X86CpuState& s = *cpu_->State();
    return Request{(flags & kOperand32) != 0u ? 4u : 2u,
                   s.lip + ((flags >> kLengthShift) & kLengthMask) - s.seg[kX86Cs].base,
                   (flags >> kReleaseShift) & kReleaseMask, (flags >> kChargedShift) & kChargedMask};
}

void X86FarReturn::Charge(const Request& r, uint32_t total) const {
    cpu_->State()->guest_cycle_counter += total - r.charged;
}

X86FarReturn::Descriptor X86FarReturn::CheckedCode(uint32_t selector) const {
    if ((selector & Loader::kSelectorIndex) == 0u) Fault("#GP", 0u, "null return selector");
    Descriptor code{};
    if (!loader_->Read(selector, cpu_->State()->ldtr, &code)) Fault("#GP", selector, "selector outside its table");
    if ((code.high & Loader::kHighCodeKind) != Loader::kHighCodeKind) {
        Fault("#GP", selector, "return selector names no code segment");
    }
    const uint32_t rpl        = selector & Loader::kSelectorRpl;
    const uint32_t dpl        = Loader::Dpl(code.high);
    const bool     conforming = (code.high & Loader::kHighConform) != 0u;
    if (conforming ? dpl > rpl : dpl != rpl) Fault("#GP", selector, "code segment DPL does not match the RPL");
    if ((code.high & Loader::kHighPresent) == 0u) Fault("#NP", selector, "code segment not present");
    return code;
}

X86FarReturn::Descriptor X86FarReturn::CheckedReturn(const X86StackFrame& stack, uint32_t outer_at, uint32_t size,
                                                     uint32_t cpl, uint32_t cs_selector, uint32_t eip) const {
    const uint32_t rpl = cs_selector & Loader::kSelectorRpl;
    if (rpl < cpl) Fault("#GP", cs_selector, "return selector RPL below CPL");
    if (rpl > cpl && !stack.PopsFit(outer_at, kStackSlots, size)) {
        Fault("#SS", 0u, "outer stack pointer beyond the stack limit");
    }
    const Descriptor code = CheckedCode(cs_selector);
    if (eip > Loader::Cache(0u, code).limit) Fault("#GP", 0u, "return EIP beyond the code segment limit");
    return code;
}

void CERFENGINE_CDECL X86FarReturn::Return(X86FarReturn* self, uint32_t flags) {
    const Request  r   = self->Decode(flags);
    X86CpuState&   s   = *self->cpu_->State();
    const uint32_t cpl = self->cpu_->Cpl();
    X86StackFrame  stack(s.seg[kX86Ss], s.gpr[kX86Esp], self->mem_);
    if (!stack.PopsFit(0u, kReturnSlots, r.size)) self->Fault("#SS", 0u, "return address beyond the stack limit");
    const uint32_t   eip         = stack.Peek(0u, r.size);
    const uint32_t   cs_selector = stack.Peek(r.size, r.size) & Loader::kSelectorMask;
    const uint32_t   outer_at    = kReturnSlots * r.size + r.release;
    const Descriptor code        = self->CheckedReturn(stack, outer_at, r.size, cpl, cs_selector, eip);
    if ((cs_selector & Loader::kSelectorRpl) > cpl) {
        self->ToOuterLevel(stack, r.size, outer_at, r.release, cs_selector, code, eip);
        self->cpu_->RefreshCodeMode();
        self->Charge(r, kClkRetOuter);
        return;
    }
    self->ToSameLevel(stack, outer_at, cs_selector, code, eip);
    self->cpu_->RefreshCodeMode();
}

void CERFENGINE_CDECL X86FarReturn::InterruptReturn(X86FarReturn* self, uint32_t flags) {
    const Request r = self->Decode(flags);
    X86CpuState&  s = *self->cpu_->State();
    if ((s.eflags & kX86EflagsNt) != 0u) {
        self->Charge(r, kClkIretTask + self->tasks_->Return(r.next_eip));
        return;
    }
    const uint32_t cpl = self->cpu_->Cpl();
    X86StackFrame  stack(s.seg[kX86Ss], s.gpr[kX86Esp], self->mem_);
    if (!stack.PopsFit(0u, kIretSlots, r.size)) self->Fault("#SS", 0u, "interrupt return frame beyond the stack limit");
    const uint32_t eip         = stack.Peek(0u, r.size);
    const uint32_t cs_selector = stack.Peek(r.size, r.size) & Loader::kSelectorMask;
    const uint32_t image       = stack.Peek(2u * r.size, r.size);
    if (r.size == kDwordBytes && (image & kX86EflagsVm) != 0u && cpl == 0u) {
        self->ToV86(stack, image, cs_selector, eip);
        self->Charge(r, kClkIretOuter);
        return;
    }
    const uint32_t   outer_at = kIretSlots * r.size;
    const Descriptor code     = self->CheckedReturn(stack, outer_at, r.size, cpl, cs_selector, eip);
    const uint32_t   eflags   = self->eflags_load_->ProtectedReturn(image, r.size, cpl);
    const bool       outer    = (cs_selector & Loader::kSelectorRpl) > cpl;
    if (outer) {
        self->ToOuterLevel(stack, r.size, outer_at, 0u, cs_selector, code, eip);
    } else {
        self->ToSameLevel(stack, outer_at, cs_selector, code, eip);
    }
    self->cpu_->SetEflags(eflags);
    self->cpu_->RefreshCodeMode();
    self->Charge(r, outer ? kClkIretOuter : kClkIretSame);
}

void X86FarReturn::ToSameLevel(X86StackFrame& stack, uint32_t bytes, uint32_t cs_selector, const Descriptor& code,
                               uint32_t eip) {
    X86CpuState& s = *cpu_->State();
    stack.Release(bytes);
    loader_->MarkAccessed(code);
    s.gpr[kX86Esp] = stack.EspRegister();
    s.seg[kX86Cs]  = Loader::Cache(cs_selector, code);
    s.lip          = s.seg[kX86Cs].base + eip;
}

void X86FarReturn::ToOuterLevel(X86StackFrame& stack, uint32_t size, uint32_t outer_at, uint32_t release,
                                uint32_t cs_selector, const Descriptor& code, uint32_t eip) {
    X86CpuState&   s       = *cpu_->State();
    const uint32_t rpl     = cs_selector & Loader::kSelectorRpl;
    const uint32_t new_esp = stack.Peek(outer_at, size);
    const uint32_t ss_sel  = stack.Peek(outer_at + size, size) & Loader::kSelectorMask;
    if ((ss_sel & Loader::kSelectorIndex) == 0u) Fault("#GP", 0u, "null return stack selector");
    Descriptor ss{};
    if (!loader_->Read(ss_sel, s.ldtr, &ss)) Fault("#GP", ss_sel, "return stack selector outside its table");
    const Loader::Refusal refusal = Loader::DataRefusal(kX86Ss, ss_sel, ss.high, rpl);
    if (refusal.why != nullptr) Fault(refusal.not_present ? "#NP" : "#GP", ss_sel, refusal.why);
    const X86Segment ss_cache = Loader::Cache(ss_sel, ss);
    const bool       big      = (ss_cache.attributes & kX86SegDefaultBig) != 0u;
    X86StackFrame    outer(ss_cache, big ? new_esp : (s.gpr[kX86Esp] & ~kSp16Mask) | (new_esp & kSp16Mask), mem_);
    outer.Release(release);
    loader_->MarkAccessed(ss);
    loader_->MarkAccessed(code);
    s.seg[kX86Cs]  = Loader::Cache(cs_selector, code);
    s.seg[kX86Ss]  = ss_cache;
    s.gpr[kX86Esp] = outer.EspRegister();
    s.lip          = s.seg[kX86Cs].base + eip;
    DropInaccessibleData(rpl);
}

void X86FarReturn::ToV86(const X86StackFrame& stack, uint32_t image, uint32_t cs_selector, uint32_t eip) {
    if (!stack.PopsFit(0u, kV86Slots, kDwordBytes)) Fault("#SS", 0u, "virtual-8086 return frame beyond the stack limit");
    if (eip > kX86V86Limit) Fault("#GP", 0u, "return EIP beyond the virtual-8086 code segment limit");
    const uint32_t eflags = eflags_load_->V86Entry(image);
    const uint32_t esp    = stack.Peek(kV86EspAt, kDwordBytes);
    uint32_t       selectors[kV86SegmentCount];
    for (uint32_t i = 0; i < kV86SegmentCount; ++i) {
        selectors[i] = stack.Peek(kV86SegmentAt + i * kDwordBytes, kDwordBytes) & Loader::kSelectorMask;
    }
    X86CpuState& s = *cpu_->State();
    for (uint32_t i = 0; i < kV86SegmentCount; ++i) s.seg[kV86Segments[i]] = X86V86Segment(selectors[i]);
    s.seg[kX86Cs]  = X86V86Segment(cs_selector);
    s.gpr[kX86Esp] = esp;
    s.lip          = s.seg[kX86Cs].base + eip;
    cpu_->SetEflags(eflags);
    cpu_->RefreshCodeMode();
}

void X86FarReturn::DropInaccessibleData(uint32_t cpl) {
    X86CpuState& s = *cpu_->State();
    for (const X86SegReg seg : kDataSegments) {
        const uint32_t attr            = s.seg[seg].attributes;
        const bool     conforming_code = (attr & (kX86SegCode | kX86SegExpandDown)) == (kX86SegCode | kX86SegExpandDown);
        const uint32_t dpl             = (attr >> kX86SegDplShift) & kDplMask;
        if (!conforming_code && dpl < cpl) s.seg[seg] = X86Segment{0u, 0u, 0u, 0u};
    }
}

}
