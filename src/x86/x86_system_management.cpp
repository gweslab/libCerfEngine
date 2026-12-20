#include "x86_system_management.h"

#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>
#include <cerfengine/x86/x86_interrupt_channel.h>
#include <cerfengine/unwind_rollback.h>
#include "x86_flags.h"
#include "x86_memory_access.h"

#include <atomic>

namespace cerfengine {

CERFENGINE_REGISTER(X86SystemManagement);

namespace {

constexpr uint32_t kStateBase       = 0x8000u;
constexpr uint32_t kHandlerOffset   = 0x8000u;
constexpr uint32_t kCr0             = 0x7FFCu;
constexpr uint32_t kCr3             = 0x7FF8u;
constexpr uint32_t kEflags          = 0x7FF4u;
constexpr uint32_t kEip             = 0x7FF0u;
constexpr uint32_t kGprBase         = 0x7FD0u;
constexpr uint32_t kDr6             = 0x7FCCu;
constexpr uint32_t kDr7             = 0x7FC8u;
constexpr uint32_t kTr              = 0x7FC4u;
constexpr uint32_t kLdtr            = 0x7FC0u;
constexpr uint32_t kSelectorBase    = 0x7FA8u;
constexpr uint32_t kIdtBase         = 0x7F94u;
constexpr uint32_t kGdtBase         = 0x7F88u;
constexpr uint32_t kRestartSlots    = 0x7F00u;
constexpr uint32_t kRevision        = 0x7EFCu;
constexpr uint32_t kSmbaseSlot      = 0x7EF8u;
constexpr uint32_t kHiddenSegments  = 0x7E00u;
constexpr uint32_t kHiddenLdtr      = 0x7E48u;
constexpr uint32_t kHiddenTr        = 0x7E54u;
constexpr uint32_t kGdtLimit        = 0x7E60u;
constexpr uint32_t kIdtLimit        = 0x7E64u;
constexpr uint32_t kCr4             = 0x7E68u;
constexpr uint32_t kStringResume    = 0x7E70u;
constexpr uint32_t kStringResumeLip = 0x7E74u;
constexpr uint32_t kCacheBytes      = 12u;
constexpr uint32_t kCacheLimit      = 4u;
constexpr uint32_t kCacheAttributes = 8u;
constexpr uint32_t kDwordBytes      = 4u;

constexpr uint32_t kRevisionBase      = 0x00030000u;
constexpr uint32_t kRevisionIoRestart = 0x00000002u;
constexpr uint32_t kTr12IoRestart     = 1u << 9;
constexpr uint32_t kIoRestartMask     = 0x0000FFFFu;
constexpr uint32_t kHaltRestartBit    = 0x00010000u;
constexpr uint32_t kSmbaseAlignMask   = 0x00007FFFu;
constexpr uint32_t kSelectorMask      = 0x0000FFFFu;
constexpr uint32_t kCsSelectorShift   = 4u;
constexpr uint32_t kCr0Em             = 1u << 2;
constexpr uint32_t kSmmDr7            = 0x00000400u;
constexpr uint32_t kFlatLimit         = 0xFFFFFFFFu;
constexpr uint32_t kSmmSegAccess = kX86SegPresent | kX86SegNotSystem | kX86SegReadWrite | kX86SegAccessed;

}

void X86SystemManagement::OnReady() {
    cpu_        = &engine_.Get<X86Cpu>();
    state_      = cpu_->State();
    memory_     = &engine_.Get<X86MemoryAccess>();
    interrupts_ = &engine_.Get<X86InterruptChannel>();
}

void X86SystemManagement::Refuse(const char* what, uint32_t value) {
    engine_.Halt(HaltReason::kUnimplemented, "X86SystemManagement: %s (0x%08X)", what, value);
}

uint32_t X86SystemManagement::Address(uint32_t offset) const {
    return (state_->smbase + kStateBase + offset) & state_->a20_mask;
}

void X86SystemManagement::Save(uint32_t offset, uint32_t value) { memory_->StorePhysicalDword(Address(offset), value); }

uint32_t X86SystemManagement::Load(uint32_t offset) { return memory_->LoadPhysicalDword(Address(offset)); }

template <class Visit>
void X86SystemManagement::VisitSaveArea(uint32_t eflags, uint32_t eip, Visit&& visit) const {
    const X86CpuState& s     = *state_;
    auto               cache = [&visit](uint32_t offset, const X86Segment& seg) {
        visit(offset, seg.base);
        visit(offset + kCacheLimit, seg.limit);
        visit(offset + kCacheAttributes, seg.attributes);
    };
    visit(kCr0, s.cr0);
    visit(kCr3, s.cr3);
    visit(kEflags, eflags);
    visit(kEip, eip);
    for (uint32_t i = 0; i < kX86NumGpr; ++i) visit(kGprBase + i * kDwordBytes, s.gpr[i]);
    visit(kDr6, s.dr6);
    visit(kDr7, s.dr7);
    visit(kTr, s.tr.selector);
    visit(kLdtr, s.ldtr.selector);
    for (uint32_t i = 0; i < kX86NumSeg; ++i) {
        visit(kSelectorBase + i * kDwordBytes, s.seg[i].selector);
        cache(kHiddenSegments + i * kCacheBytes, s.seg[i]);
    }
    cache(kHiddenLdtr, s.ldtr);
    cache(kHiddenTr, s.tr);
    visit(kIdtBase, s.idtr.base);
    visit(kGdtBase, s.gdtr.base);
    visit(kIdtLimit, s.idtr.limit);
    visit(kGdtLimit, s.gdtr.limit);
    visit(kCr4, s.cr4);
    visit(kStringResume, s.string_resume);
    visit(kStringResumeLip, s.string_resume_lip);
    visit(kRestartSlots, 0u);
    visit(kRevision, kRevisionBase | ((s.msr_tr12 & kTr12IoRestart) != 0u ? kRevisionIoRestart : 0u));
    visit(kSmbaseSlot, s.smbase);
}

void X86SystemManagement::UndoEntry() {
    state_->smm = 0u;
    std::atomic_ref<uint32_t>(state_->smi_latched).store(1u, std::memory_order_release);
    interrupts_->RequestSmiDispatch();
}

void X86SystemManagement::LoadCache(uint32_t offset, uint32_t selector, X86Segment& seg) {
    seg = X86Segment{selector & kSelectorMask, Load(offset), Load(offset + kCacheLimit), Load(offset + kCacheAttributes)};
}

void X86SystemManagement::Dispatch() {
    interrupts_->ClearSmiDispatch();
    if (state_->smm != 0u) return;
    if (std::atomic_ref<uint32_t>(state_->smi_latched).exchange(0u, std::memory_order_acq_rel) == 0u) return;
    Enter();
}

void X86SystemManagement::Enter() {
    X86CpuState&   s      = *state_;
    const uint32_t eflags = X86Flags::Current(s);
    const uint32_t eip    = cpu_->Eip();
    UnwindRollback still_pending([this] { UndoEntry(); });
    cpu_->SetSmmActive(true);
    uint32_t undecoded = 0u;
    bool     decoded   = true;
    VisitSaveArea(eflags, eip, [this, &undecoded, &decoded](uint32_t offset, uint32_t) {
        if (decoded && !memory_->StoreDecodes(Address(offset))) {
            decoded   = false;
            undecoded = Address(offset);
        }
    });
    if (!decoded) {
        still_pending.Commit();
        UndoEntry();
        engine_.Halt(HaltReason::kUnmappedPhysical, "X86SystemManagement: SMI state save at PA 0x%08X reaches no device",
                     undecoded);
    }
    VisitSaveArea(eflags, eip, [this](uint32_t offset, uint32_t value) { Save(offset, value); });
    still_pending.Commit();
    cpu_->SetEflags(kX86EflagsReserved1);
    s.cr0 &= ~(kX86Cr0Pe | kCr0Em | kX86Cr0Ts | kX86Cr0Pg);
    s.dr7 = kSmmDr7;
    for (X86Segment& seg : s.seg) seg = X86Segment{0u, 0u, kFlatLimit, kSmmSegAccess};
    s.seg[kX86Cs] = X86Segment{(s.smbase >> kCsSelectorShift) & kSelectorMask, s.smbase, kFlatLimit, kSmmSegAccess};
    s.string_resume     = 0u;
    s.string_resume_lip = 0u;
    s.lip               = s.smbase + kHandlerOffset;
    cpu_->RefreshCodeMode();
}

void CERFENGINE_CDECL X86SystemManagement::Resume(X86SystemManagement* self) {
    if (self->state_->smm == 0u) self->Refuse("RSM outside SMM raises #UD, which is not modeled", 0u);
    self->Leave();
}

void X86SystemManagement::Leave() {
    X86CpuState&     s     = *state_;
    const SavedState saved = ReadSaveArea();
    UnwindRollback   still_in_smm([&s] { s.smm = 1u; });
    cpu_->SetSmmActive(false);
    still_in_smm.Commit();
    Restore(saved);
    if (std::atomic_ref<uint32_t>(s.smi_latched).load(std::memory_order_acquire) != 0u) interrupts_->RequestSmiDispatch();
}

X86SystemManagement::SavedState X86SystemManagement::ReadSaveArea() {
    SavedState saved{};
    saved.cr0 = Load(kCr0);
    if (((saved.cr0 & kX86Cr0Pg) != 0u && (saved.cr0 & kX86Cr0Pe) == 0u) ||
        ((saved.cr0 & kX86Cr0Nw) != 0u && (saved.cr0 & kX86Cr0Cd) == 0u))
        Refuse("RSM restores an illegal CR0, which enters the shutdown state", saved.cr0);
    saved.cr4 = Load(kCr4);
    if (saved.cr4 != 0u) Refuse("RSM restores a nonzero CR4, which is not modeled", saved.cr4);
    saved.smbase = Load(kSmbaseSlot);
    if ((saved.smbase & kSmbaseAlignMask) != 0u)
        Refuse("RSM loads an SMBASE without 32-KB alignment (shutdown)", saved.smbase);
    const uint32_t slots = Load(kRestartSlots);
    if ((slots & kIoRestartMask) != 0u) Refuse("RSM I/O instruction restart is not modeled", slots);
    if ((slots & kHaltRestartBit) != 0u) Refuse("RSM auto HALT restart is not modeled", slots);
    for (uint32_t i = 0; i < kX86NumGpr; ++i) saved.gpr[i] = Load(kGprBase + i * kDwordBytes);
    for (uint32_t i = 0; i < kX86NumSeg; ++i) {
        LoadCache(kHiddenSegments + i * kCacheBytes, Load(kSelectorBase + i * kDwordBytes), saved.seg[i]);
    }
    LoadCache(kHiddenLdtr, Load(kLdtr), saved.ldtr);
    LoadCache(kHiddenTr, Load(kTr), saved.tr);
    saved.idtr              = X86TableRegister{Load(kIdtBase), Load(kIdtLimit)};
    saved.gdtr              = X86TableRegister{Load(kGdtBase), Load(kGdtLimit)};
    saved.dr6               = Load(kDr6);
    saved.dr7               = Load(kDr7);
    saved.cr3               = Load(kCr3);
    saved.string_resume     = Load(kStringResume);
    saved.string_resume_lip = Load(kStringResumeLip);
    saved.eflags            = Load(kEflags);
    saved.eip               = Load(kEip);
    return saved;
}

void X86SystemManagement::Restore(const SavedState& saved) {
    X86CpuState& s = *state_;
    for (uint32_t i = 0; i < kX86NumGpr; ++i) s.gpr[i] = saved.gpr[i];
    for (uint32_t i = 0; i < kX86NumSeg; ++i) s.seg[i] = saved.seg[i];
    s.ldtr              = saved.ldtr;
    s.tr                = saved.tr;
    s.idtr              = saved.idtr;
    s.gdtr              = saved.gdtr;
    s.dr6               = saved.dr6;
    s.dr7               = saved.dr7;
    s.cr3               = saved.cr3;
    s.string_resume     = saved.string_resume;
    s.string_resume_lip = saved.string_resume_lip;
    s.cr0               = saved.cr0;
    s.cr4               = saved.cr4;
    s.smbase            = saved.smbase;
    cpu_->SetEflags(saved.eflags);
    s.lip = s.seg[kX86Cs].base + saved.eip;
    if (cpu_->LineFillsEnabled()) s.cache_may_hold_lines = 1u;
    cpu_->RefreshCodeMode();
}

}
