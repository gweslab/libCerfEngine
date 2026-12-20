#include "x86_far_transfer.h"

#include <cerfengine/x86/x86_cpu.h>

#include "x86_memory_access.h"
#include "x86_stack_frame.h"
#include "x86_task_state.h"

namespace cerfengine {

CERFENGINE_REGISTER(X86FarTransfer);

namespace {

using Loader = X86SegmentLoader;

constexpr uint32_t kLengthMask        = 0xFu;
constexpr uint32_t kChargedMask       = 0xFFu;
constexpr uint32_t kIp16Mask          = 0x0000FFFFu;
constexpr uint32_t kTypeCallGate16    = 0x4u;
constexpr uint32_t kTypeTaskGate      = 0x5u;
constexpr uint32_t kTypeCallGate32    = 0xCu;
constexpr uint32_t kGateParamMask     = 0x1Fu;
constexpr uint32_t kGateSelectorShift = 16u;
constexpr uint32_t kGateOffsetHigh    = 0xFFFF0000u;
constexpr uint32_t kWordAccess        = 1u;
constexpr uint32_t kDwordAccess       = 2u;
constexpr uint32_t kReturnSlots       = 2u;
constexpr uint32_t kOuterStackSlots   = 2u;

constexpr uint32_t kClkJmpGate         = 18u;
constexpr uint32_t kClkJmpTss          = 19u;
constexpr uint32_t kClkJmpTaskGate     = 20u;
constexpr uint32_t kClkCallTask        = 21u;
constexpr uint32_t kClkCallGate        = 22u;
constexpr uint32_t kClkCallInner       = 44u;
constexpr uint32_t kClkCallInnerParams = 45u;
constexpr uint32_t kClkPerParam        = 2u;

uint32_t GateType(uint32_t high) { return (high >> Loader::kHighTypeShift) & Loader::kSystemType; }

}

void X86FarTransfer::OnReady() {
    cpu_    = &engine_.Get<X86Cpu>();
    mem_    = &engine_.Get<X86MemoryAccess>();
    loader_ = &engine_.Get<X86SegmentLoader>();
    tasks_  = &engine_.Get<X86TaskState>();
}

void X86FarTransfer::Fault(const char* exception, uint32_t selector, const char* why) const {
    engine_.Halt(HaltReason::kUnimplemented,
                 "X86FarTransfer: far transfer at selector 0x%04X raises %s (%s), whose delivery is not modeled",
                 selector, exception, why);
}

X86FarTransfer::Request X86FarTransfer::Decode(uint32_t flags) const {
    const X86CpuState& s    = *cpu_->State();
    const uint32_t     size = (flags & kOperand32) != 0u ? 4u : 2u;
    const uint32_t     next = s.lip + ((flags >> kLengthShift) & kLengthMask) - s.seg[kX86Cs].base;
    return Request{(flags & kCall) != 0u, size, size == 2u ? next & kIp16Mask : next,
                   (flags >> kChargedShift) & kChargedMask};
}

void CERFENGINE_CDECL X86FarTransfer::Pointer(X86FarTransfer* self, uint32_t flags, uint32_t selector,
                                              uint32_t offset) {
    self->Transfer(self->Decode(flags), selector, offset);
}

void CERFENGINE_CDECL X86FarTransfer::Indirect(X86FarTransfer* self, uint32_t flags, uint32_t linear) {
    const Request  r        = self->Decode(flags);
    const uint32_t offset   = X86MemoryAccess::kLoad[r.size == 4u ? kDwordAccess : kWordAccess](linear, self->mem_);
    const uint32_t selector = X86MemoryAccess::kLoad[kWordAccess](linear + r.size, self->mem_);
    self->Transfer(r, selector, offset);
}

void X86FarTransfer::Transfer(const Request& r, uint32_t selector, uint32_t offset) {
    selector &= Loader::kSelectorMask;
    if ((selector & Loader::kSelectorIndex) == 0u) Fault("#GP", 0u, "null selector");
    Descriptor d{};
    if (!loader_->Read(selector, cpu_->State()->ldtr, &d)) Fault("#GP", selector, "selector outside its table");
    if ((d.high & Loader::kHighNotSystem) != 0u) {
        if ((d.high & Loader::kHighCode) == 0u) Fault("#GP", selector, "data segment as the target");
        ToCode(r, selector, d, offset);
        return;
    }
    const uint32_t type = GateType(d.high);
    if (type == kTypeCallGate16 || type == kTypeCallGate32) {
        ThroughGate(r, selector, d);
        return;
    }
    if (type == kTypeTaskGate || X86TaskState::IsTss(d.high)) {
        ToTask(r, selector, d);
        return;
    }
    Fault("#GP", selector, "descriptor is no code segment, call gate, task gate or TSS");
}

void X86FarTransfer::CheckCode(uint32_t selector, const Descriptor& code, bool via_gate, bool call) const {
    const uint32_t cpl = cpu_->Cpl();
    const uint32_t dpl = Loader::Dpl(code.high);
    if ((code.high & Loader::kHighCodeKind) != Loader::kHighCodeKind) Fault("#GP", selector, "no code segment");
    const bool conforming = (code.high & Loader::kHighConform) != 0u;
    if (conforming || (via_gate && call)) {
        if (dpl > cpl) Fault("#GP", selector, "code segment DPL above CPL");
    } else {
        if (!via_gate && (selector & Loader::kSelectorRpl) > cpl) Fault("#GP", selector, "selector RPL above CPL");
        if (dpl != cpl) Fault("#GP", selector, "non-conforming code segment DPL differs from CPL");
    }
    if ((code.high & Loader::kHighPresent) == 0u) Fault("#NP", selector, "code segment not present");
}

uint32_t X86FarTransfer::CheckedEip(const Descriptor& code, uint32_t eip) const {
    if (eip > Loader::Cache(0u, code).limit) Fault("#GP", 0u, "instruction pointer beyond the code segment limit");
    return eip;
}

uint32_t X86FarTransfer::PushReturn(uint32_t size, uint32_t return_eip) const {
    const X86CpuState& s = *cpu_->State();
    X86StackFrame      stack(s.seg[kX86Ss], s.gpr[kX86Esp], mem_);
    if (!stack.PushesFit(kReturnSlots, size)) Fault("#SS", 0u, "no room on the stack for the return address");
    stack.Push(s.seg[kX86Cs].selector, size);
    stack.Push(return_eip, size);
    return stack.EspRegister();
}

void X86FarTransfer::LoadCode(uint32_t selector, const Descriptor& code, uint32_t eip, uint32_t cpl) {
    X86CpuState& s = *cpu_->State();
    s.seg[kX86Cs]  = Loader::Cache((selector & ~Loader::kSelectorRpl) | cpl, code);
    s.lip          = s.seg[kX86Cs].base + eip;
    cpu_->RefreshCodeMode();
}

void X86FarTransfer::Charge(const Request& r, uint32_t total) const {
    cpu_->State()->guest_cycle_counter += total - r.charged;
}

void X86FarTransfer::ToCode(const Request& r, uint32_t selector, const Descriptor& code, uint32_t offset) {
    CheckCode(selector, code, false, r.call);
    const uint32_t eip = CheckedEip(code, r.size == 2u ? offset & kIp16Mask : offset);
    X86CpuState&   s   = *cpu_->State();
    const uint32_t esp = r.call ? PushReturn(r.size, r.return_eip) : s.gpr[kX86Esp];
    loader_->MarkAccessed(code);
    s.gpr[kX86Esp] = esp;
    LoadCode(selector, code, eip, cpu_->Cpl());
}

void X86FarTransfer::ThroughGate(const Request& r, uint32_t selector, const Descriptor& gate) {
    const uint32_t cpl      = cpu_->Cpl();
    const uint32_t gate_dpl = Loader::Dpl(gate.high);
    if (gate_dpl < cpl || gate_dpl < (selector & Loader::kSelectorRpl)) {
        Fault("#GP", selector, "call gate DPL below CPL or RPL");
    }
    if ((gate.high & Loader::kHighPresent) == 0u) Fault("#NP", selector, "call gate not present");
    const uint32_t code_selector = (gate.low >> kGateSelectorShift) & Loader::kSelectorMask;
    if ((code_selector & Loader::kSelectorIndex) == 0u) Fault("#GP", 0u, "call gate names a null code selector");
    Descriptor code{};
    if (!loader_->Read(code_selector, cpu_->State()->ldtr, &code)) {
        Fault("#GP", code_selector, "call gate code selector outside its table");
    }
    CheckCode(code_selector, code, true, r.call);
    const bool     gate32 = GateType(gate.high) == kTypeCallGate32;
    const uint32_t offset = gate32 ? (gate.low & kIp16Mask) | (gate.high & kGateOffsetHigh) : gate.low & kIp16Mask;
    const uint32_t eip    = CheckedEip(code, offset);
    const bool     conforming = (code.high & Loader::kHighConform) != 0u;
    if (r.call && !conforming && Loader::Dpl(code.high) < cpl) {
        MorePrivilege(r, gate, code_selector, code, eip);
        return;
    }
    X86CpuState&   s   = *cpu_->State();
    const uint32_t esp = r.call ? PushReturn(gate32 ? 4u : 2u, r.return_eip) : s.gpr[kX86Esp];
    loader_->MarkAccessed(code);
    s.gpr[kX86Esp] = esp;
    LoadCode(code_selector, code, eip, cpl);
    Charge(r, r.call ? kClkCallGate : kClkJmpGate);
}

void X86FarTransfer::MorePrivilege(const Request& r, const Descriptor& gate, uint32_t code_selector,
                                   const Descriptor& code, uint32_t eip) {
    X86CpuState&                   s       = *cpu_->State();
    const uint32_t                 new_cpl = Loader::Dpl(code.high);
    const X86TaskState::InnerStack inner   = tasks_->StackFor(new_cpl);
    const uint32_t                 ss_sel  = inner.ss & Loader::kSelectorMask;
    if ((ss_sel & Loader::kSelectorIndex) == 0u) Fault("#TS", 0u, "null inner stack selector");
    Descriptor ss{};
    if (!loader_->Read(ss_sel, s.ldtr, &ss)) Fault("#TS", ss_sel, "inner stack selector outside its table");
    const Loader::Refusal refusal = Loader::DataRefusal(kX86Ss, ss_sel, ss.high, new_cpl);
    if (refusal.why != nullptr) Fault(refusal.not_present ? "#SS" : "#TS", ss_sel, refusal.why);
    const X86Segment ss_cache = Loader::Cache(ss_sel, ss);
    const uint32_t   size     = GateType(gate.high) == kTypeCallGate32 ? 4u : 2u;
    const uint32_t   params   = gate.high & kGateParamMask;
    const bool       big      = (ss_cache.attributes & kX86SegDefaultBig) != 0u;
    const uint32_t   esp      = big ? inner.esp : (s.gpr[kX86Esp] & ~kIp16Mask) | (inner.esp & kIp16Mask);
    X86StackFrame    outer(s.seg[kX86Ss], s.gpr[kX86Esp], mem_);
    X86StackFrame    stack(ss_cache, esp, mem_);
    if (!stack.PushesFit(kOuterStackSlots + params + kReturnSlots, size)) {
        Fault("#SS", ss_sel, "no room on the inner stack");
    }
    if (!outer.PopsFit(0u, params, size)) Fault("#SS", 0u, "call gate parameters lie beyond the stack limit");
    uint32_t copied[kGateParamMask + 1u] = {};
    for (uint32_t i = 0; i < params; ++i) copied[i] = outer.Peek(i * size, size);
    stack.Push(s.seg[kX86Ss].selector, size);
    stack.Push(s.gpr[kX86Esp], size);
    for (uint32_t i = params; i > 0u; --i) stack.Push(copied[i - 1u], size);
    stack.Push(s.seg[kX86Cs].selector, size);
    stack.Push(r.return_eip, size);
    loader_->MarkAccessed(ss);
    loader_->MarkAccessed(code);
    s.seg[kX86Ss]  = ss_cache;
    s.gpr[kX86Esp] = stack.EspRegister();
    LoadCode(code_selector, code, eip, new_cpl);
    Charge(r, params == 0u ? kClkCallInner : kClkCallInnerParams + kClkPerParam * params);
}

void X86FarTransfer::ToTask(const Request& r, uint32_t selector, const Descriptor& d) {
    const uint32_t cpl = cpu_->Cpl();
    const uint32_t dpl = Loader::Dpl(d.high);
    if (dpl < cpl || dpl < (selector & Loader::kSelectorRpl)) Fault("#GP", selector, "task DPL below CPL or RPL");
    const bool gate         = GateType(d.high) == kTypeTaskGate;
    uint32_t   tss_selector = selector;
    Descriptor tss          = d;
    if (gate) {
        if ((d.high & Loader::kHighPresent) == 0u) Fault("#NP", selector, "task gate not present");
        tss_selector = (d.low >> kGateSelectorShift) & Loader::kSelectorMask;
        if ((tss_selector & Loader::kSelectorTable) != 0u || !loader_->Read(tss_selector, X86Segment{}, &tss)) {
            Fault("#GP", tss_selector, "task gate names a TSS selector outside the GDT");
        }
        if (!X86TaskState::IsTss(tss.high)) Fault("#GP", tss_selector, "task gate names no TSS");
    } else if ((selector & Loader::kSelectorTable) != 0u) {
        Fault("#GP", selector, "TSS selector references the LDT");
    }
    const auto     source = r.call ? X86TaskState::Source::kCall : X86TaskState::Source::kJump;
    const uint32_t ts     = tasks_->Switch(source, tss_selector, tss, r.return_eip);
    Charge(r, (r.call ? kClkCallTask : gate ? kClkJmpTaskGate : kClkJmpTss) + ts);
}

}
