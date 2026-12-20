#include <cerfengine/x86/x86_cpu.h>

#include <cerfengine/cycle_count.h>

#include <atomic>

namespace cerfengine {

CERFENGINE_REGISTER(X86Cpu);

namespace {

constexpr uint32_t kResetEflags    = kX86EflagsReserved1;
constexpr uint32_t kResetEip       = 0x0000FFF0u;
constexpr uint32_t kResetCr0       = kX86Cr0Cd | kX86Cr0Nw | kX86Cr0Et;
constexpr uint32_t kResetCsSel     = 0xF000u;
constexpr uint32_t kResetCsBase    = 0xFFFF0000u;
constexpr uint32_t kResetLimit     = 0xFFFFu;
constexpr uint32_t kResetDr6       = 0xFFFF0FF0u;
constexpr uint32_t kResetDr7       = 0x00000400u;
constexpr uint32_t kResetSegAccess = kX86SegPresent | kX86SegNotSystem | kX86SegReadWrite | kX86SegAccessed;
constexpr uint32_t kResetLdtrTrAccess = kX86SegPresent | kX86SegReadWrite;
constexpr uint32_t kA20Bit         = 1u << 20;

constexpr X86Segment RealSegment(uint32_t selector, uint32_t base, uint32_t access) {
    return X86Segment{selector, base, kResetLimit, access};
}

}

void X86Cpu::ResetState(X86ResetKind kind) {
    const uint32_t cr0 = kind == X86ResetKind::kInit ? (state_.cr0 & (kX86Cr0Cd | kX86Cr0Nw)) | kX86Cr0Et : kResetCr0;
    for (uint32_t& r : state_.gpr) r = 0u;
    state_.gpr[kX86Edx] = engine_.GetSetup().x86.reset_edx;
    state_.eflags       = kResetEflags;
    state_.cc_op        = kX86CcOpEflags;
    state_.cc_dst       = 0u;
    state_.cc_src       = 0u;
    state_.cc_src2      = 0u;
    for (uint32_t s = 0; s < kX86NumSeg; ++s) state_.seg[s] = RealSegment(0u, 0u, kResetSegAccess);
    state_.seg[kX86Cs] = RealSegment(kResetCsSel, kResetCsBase, kResetSegAccess);
    state_.ldtr        = RealSegment(0u, 0u, kResetLdtrTrAccess);
    state_.tr          = RealSegment(0u, 0u, kResetLdtrTrAccess);
    state_.gdtr        = X86TableRegister{0u, kResetLimit};
    state_.idtr        = X86TableRegister{0u, kResetLimit};
    state_.cr0         = cr0;
    if (kind == X86ResetKind::kReset) {
        state_.msr_tr1     = 0u;
        state_.msr_tr12    = 0u;
        state_.smbase      = kX86SmbaseReset;
        state_.smi_latched = 0u;
        const uint64_t now  = ExtendCycleCounter(state_);
        state_.tsc_base_low  = static_cast<uint32_t>(now);
        state_.tsc_base_high = static_cast<uint32_t>(now >> 32);
    }
    if (state_.smm != 0u) SetSmmActive(false);
    state_.interrupt_shadow = 0u;
    state_.cr2         = 0u;
    state_.cr3         = 0u;
    state_.cr4         = 0u;
    for (uint32_t& r : state_.dr) r = 0u;
    state_.dr6         = kResetDr6;
    state_.dr7         = kResetDr7;
    state_.deep_sleep        = 0u;
    state_.mmio_access       = 0u;
    state_.string_resume     = 0u;
    state_.string_resume_lip = 0u;
    state_.cache_may_hold_lines = LineFillsEnabled() ? 1u : 0u;
    state_.lip               = kResetCsBase + kResetEip;
    RefreshCodeMode();
}

void X86Cpu::SetSmmActive(bool active) {
    state_.smm               = active ? 1u : 0u;
    const X86SmmHooks& hooks = engine_.GetSetup().x86_smm;
    hooks.active(hooks.context, active);
}

void X86Cpu::SetEflags(uint32_t value) {
    state_.eflags = (value & kX86EflagsDefined) | kX86EflagsReserved1;
    state_.cc_op  = kX86CcOpEflags;
    RecheckInterruptLine();
}

void X86Cpu::RecheckInterruptLine() {
    if ((state_.eflags & kX86EflagsIf) == 0u) return;
    if (std::atomic_ref<uint32_t>(state_.intr_line).load(std::memory_order_acquire) == 0u) return;
    std::atomic_ref<uint32_t>(state_.chain_exit_request).fetch_or(kX86ChainExitInterrupt, std::memory_order_acq_rel);
}

uint64_t X86Cpu::TimeStampCounter() {
    const uint64_t base = (static_cast<uint64_t>(state_.tsc_base_high) << 32) | state_.tsc_base_low;
    return ExtendCycleCounter(state_) - base;
}

void X86Cpu::SetTimeStampCounter(uint64_t value) {
    const uint64_t base  = ExtendCycleCounter(state_) - value;
    state_.tsc_base_low  = static_cast<uint32_t>(base);
    state_.tsc_base_high = static_cast<uint32_t>(base >> 32);
}

void CERFENGINE_CDECL X86Cpu::ReadTimeStampCounter(X86Cpu* self) {
    const uint64_t tsc              = self->TimeStampCounter();
    self->state_.gpr[kX86Eax]       = static_cast<uint32_t>(tsc);
    self->state_.gpr[kX86Edx]       = static_cast<uint32_t>(tsc >> 32);
}

void X86Cpu::SetA20Masked(bool masked) {
    state_.a20_mask = masked ? ~kA20Bit : ~0u;
    RefreshCodeMode();
}

bool X86Cpu::LinearToPa(uint32_t linear, uint32_t* pa) const {
    if ((state_.cr0 & kX86Cr0Pg) != 0u) return false;
    *pa = linear & state_.a20_mask;
    return true;
}

uint32_t X86Cpu::PhysicalOrHalt(uint32_t linear, const char* who) const {
    uint32_t pa = 0u;
    if (!LinearToPa(linear, &pa)) {
        engine_.Halt(HaltReason::kUnimplemented, "%s: access to linear 0x%08X with paging on", who, linear);
    }
    return pa;
}

Cacheability X86Cpu::AccessCacheability() const {
    if (!LineFillsEnabled() && state_.cache_may_hold_lines == 0u) return Cacheability::kUncached;
    return Cacheability::kUnmodeled;
}

void X86Cpu::RefreshCodeMode() {
    const bool protected_mode = (state_.cr0 & kX86Cr0Pe) != 0u;
    const bool v86            = protected_mode && (state_.eflags & kX86EflagsVm) != 0u;
    const uint32_t cpl        = !protected_mode ? 0u : v86 ? 3u : (state_.seg[kX86Cs].selector & 3u);
    uint32_t       mode       = cpl << kX86CodeModeCplShift;
    if (protected_mode && !v86 && (state_.seg[kX86Cs].attributes & kX86SegDefaultBig) != 0u) mode |= kX86CodeMode32;
    if (protected_mode) mode |= kX86CodeModeProtected;
    if (v86) mode |= kX86CodeModeV86;
    if (state_.a20_mask != ~0u) mode |= kX86CodeModeA20Masked;
    if (state_.interrupt_shadow != 0u) mode |= kX86CodeModeInterruptShadow;
    if ((state_.seg[kX86Ss].attributes & kX86SegDefaultBig) != 0u) mode |= kX86CodeModeStack32;
    if (protected_mode && !v86) {
        for (uint32_t s = 0; s < kX86NumSeg; ++s) {
            const uint32_t attr     = state_.seg[s].attributes;
            const bool     code     = (attr & kX86SegCode) != 0u;
            const bool     readable = (attr & kX86SegReadWrite) != 0u;
            const bool     usable   = (attr & kX86SegPresent) != 0u;
            if (!usable || code || !readable) mode |= 1u << (kX86CodeModeNoWriteShift + s);
            if (!usable || (code && !readable)) mode |= 1u << (kX86CodeModeNoReadShift + s);
            if (code || (attr & kX86SegExpandDown) == 0u) continue;
            mode |= 1u << (kX86CodeModeExpandDownShift + s);
            if ((attr & kX86SegDefaultBig) != 0u) mode |= 1u << (kX86CodeModeExpandBigShift + s);
        }
    }
    state_.code_mode = mode;
}

}
