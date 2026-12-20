#include "x86_task_state.h"

#include <cerfengine/x86/x86_cpu.h>

#include "x86_flags.h"
#include "x86_memory_access.h"

namespace cerfengine {

CERFENGINE_REGISTER(X86TaskState);

namespace {

using Loader = X86SegmentLoader;

constexpr uint32_t kTypeTss        = 0x1u;
constexpr uint32_t kTypeTssMask    = 0x5u;
constexpr uint32_t kType32         = 0x8u;
constexpr uint32_t kTypeBusy       = 0x2u;
constexpr uint32_t kTypeLdt        = 0x2u;
constexpr uint32_t kHighBusy       = kTypeBusy << Loader::kHighTypeShift;
constexpr uint32_t kHighKind       = Loader::kHighNotSystem | (Loader::kSystemType << Loader::kHighTypeShift);
constexpr uint32_t kHighLdt        = kTypeLdt << Loader::kHighTypeShift;
constexpr uint32_t kHighWordOffset = 4u;
constexpr uint32_t kTss32MinLimit  = 0x67u;
constexpr uint32_t kTss16MinLimit  = 0x2Bu;

constexpr uint32_t k32Stack0      = 0x04u;
constexpr uint32_t k32StackStride = 8u;
constexpr uint32_t k32StackSs     = 4u;
constexpr uint32_t k32StackLast   = 7u;
constexpr uint32_t k32Cr3         = 0x1Cu;
constexpr uint32_t k32Eip         = 0x20u;
constexpr uint32_t k32Eflags      = 0x24u;
constexpr uint32_t k32Gpr         = 0x28u;
constexpr uint32_t k32Seg         = 0x48u;
constexpr uint32_t k32Ldt         = 0x60u;
constexpr uint32_t k32Trap        = 0x64u;
constexpr uint32_t k16Stack0      = 0x02u;
constexpr uint32_t k16StackStride = 4u;
constexpr uint32_t k16StackSs     = 2u;
constexpr uint32_t k16StackLast   = 3u;
constexpr uint32_t k16Ip          = 0x0Eu;
constexpr uint32_t k16Flags       = 0x10u;
constexpr uint32_t k16Gpr         = 0x12u;
constexpr uint32_t k16Seg         = 0x22u;
constexpr uint32_t k16Ldt         = 0x2Au;
constexpr uint32_t k16SegCount    = 4u;
constexpr uint32_t kTrapBit       = 1u;

constexpr uint32_t kLow16             = 0x0000FFFFu;
constexpr uint32_t kHigh16            = 0xFFFF0000u;
constexpr uint32_t kDr7LocalEnables   = 0x55u;
constexpr uint32_t kClkToTss32        = 85u;
constexpr uint32_t kClkToTss16        = 87u;
constexpr uint32_t kClkToV86Tss       = 71u;

constexpr uint32_t kByteAccess  = 0u;
constexpr uint32_t kWordAccess  = 1u;
constexpr uint32_t kDwordAccess = 2u;

constexpr X86SegReg kDataSegments[] = {kX86Ss, kX86Es, kX86Ds, kX86Fs, kX86Gs};

bool HoldsTss(const X86Segment& tr) {
    return (tr.attributes & (kX86SegNotSystem | kX86SegPresent)) == kX86SegPresent &&
           (tr.attributes & kTypeTssMask) == kTypeTss;
}

}

void X86TaskState::OnReady() {
    cpu_    = &engine_.Get<X86Cpu>();
    mem_    = &engine_.Get<X86MemoryAccess>();
    loader_ = &engine_.Get<X86SegmentLoader>();
}

void X86TaskState::Fault(const char* exception, uint32_t selector, const char* why) const {
    engine_.Halt(HaltReason::kUnimplemented,
                 "X86TaskState: task switch at selector 0x%04X raises %s (%s), whose delivery is not modeled", selector,
                 exception, why);
}

bool X86TaskState::IsTss(uint32_t high) {
    if ((high & Loader::kHighNotSystem) != 0u) return false;
    return ((high >> Loader::kHighTypeShift) & kTypeTssMask) == kTypeTss;
}

X86TaskState::InnerStack X86TaskState::StackFor(uint32_t cpl) const {
    const X86Segment& tr = cpu_->State()->tr;
    if (!HoldsTss(tr)) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86TaskState: inner stack of privilege %u read with no TSS in TR (selector 0x%04X attributes "
                     "0x%04X)",
                     cpl, tr.selector, tr.attributes);
    }
    const bool     tss32 = (tr.attributes & kType32) != 0u;
    const uint32_t at    = tss32 ? k32Stack0 + cpl * k32StackStride : k16Stack0 + cpl * k16StackStride;
    if (at + (tss32 ? k32StackLast : k16StackLast) > tr.limit) Fault("#TS", tr.selector, "TSS too small for the stack");
    const auto word = X86MemoryAccess::kLoad[kWordAccess];
    if (tss32) return {word(tr.base + at + k32StackSs, mem_), X86MemoryAccess::kLoad[kDwordAccess](tr.base + at, mem_)};
    return {word(tr.base + at + k16StackSs, mem_), word(tr.base + at, mem_)};
}

X86TaskState::Image X86TaskState::ReadImage(uint32_t base, bool tss32) const {
    const auto dword = X86MemoryAccess::kLoad[kDwordAccess];
    const auto word  = X86MemoryAccess::kLoad[kWordAccess];
    Image      image{};
    image.tss32 = tss32;
    if (tss32) {
        image.cr3    = dword(base + k32Cr3, mem_);
        image.eip    = dword(base + k32Eip, mem_);
        image.eflags = dword(base + k32Eflags, mem_);
        for (uint32_t i = 0; i < kX86NumGpr; ++i) image.gpr[i] = dword(base + k32Gpr + i * 4u, mem_);
        for (uint32_t i = 0; i < kX86NumSeg; ++i) image.sel[i] = word(base + k32Seg + i * 4u, mem_);
        image.ldt  = word(base + k32Ldt, mem_);
        image.trap = (X86MemoryAccess::kLoad[kByteAccess](base + k32Trap, mem_) & kTrapBit) != 0u;
        return image;
    }
    image.eip    = word(base + k16Ip, mem_);
    image.eflags = word(base + k16Flags, mem_);
    for (uint32_t i = 0; i < kX86NumGpr; ++i) image.gpr[i] = word(base + k16Gpr + i * 2u, mem_);
    for (uint32_t i = 0; i < k16SegCount; ++i) image.sel[i] = word(base + k16Seg + i * 2u, mem_);
    image.ldt = word(base + k16Ldt, mem_);
    return image;
}

uint32_t X86TaskState::NewEflags(const Image& image, Source source) const {
    const uint32_t current = X86Flags::Current(*cpu_->State());
    const uint32_t kept    = current & kHigh16 & ~kX86EflagsVm;
    uint32_t       eflags  = image.tss32 ? image.eflags : kept | (image.eflags & kLow16);
    if (source == Source::kCall) eflags |= kX86EflagsNt;
    if (source == Source::kIret && cpu_->Cpl() != 0u) eflags = (eflags & ~kX86EflagsVm) | (current & kX86EflagsVm);
    return eflags;
}

void X86TaskState::QualifyLdt(uint32_t ldt, X86Segment* out) const {
    if ((ldt & Loader::kSelectorIndex) == 0u) {
        *out = X86Segment{ldt, 0u, 0u, 0u};
        return;
    }
    Loader::Descriptor d{};
    if ((ldt & Loader::kSelectorTable) != 0u || !loader_->Read(ldt, X86Segment{}, &d)) {
        Fault("#TS", ldt, "LDT selector of the new task lies outside the GDT");
    }
    if ((d.high & kHighKind) != kHighLdt) Fault("#TS", ldt, "LDT selector of the new task names no LDT");
    if ((d.high & Loader::kHighPresent) == 0u) Fault("#TS", ldt, "LDT of the new task not present");
    *out = Loader::Cache(ldt, d);
}

void X86TaskState::QualifyCode(const Image& image, const X86Segment& ldtr, uint32_t cpl, Loaded* out) const {
    const uint32_t     sel = image.sel[kX86Cs];
    Loader::Descriptor d{};
    if ((sel & Loader::kSelectorIndex) == 0u || !loader_->Read(sel, ldtr, &d)) {
        Fault("#TS", sel, "CS selector of the new task is null or outside its table");
    }
    if ((d.high & Loader::kHighCodeKind) != Loader::kHighCodeKind) {
        Fault("#TS", sel, "CS of the new task names no code segment");
    }
    const uint32_t dpl        = Loader::Dpl(d.high);
    const bool     conforming = (d.high & Loader::kHighConform) != 0u;
    if (conforming ? dpl > cpl : dpl != cpl) Fault("#TS", sel, "code segment DPL does not match the CS RPL");
    if ((d.high & Loader::kHighPresent) == 0u) Fault("#NP", sel, "code segment of the new task not present");
    out->desc[kX86Cs]      = d;
    out->described[kX86Cs] = true;
    out->seg[kX86Cs]       = Loader::Cache(sel, d);
    if (image.eip > out->seg[kX86Cs].limit) Fault("#GP", 0u, "EIP of the new task lies beyond its CS limit");
}

void X86TaskState::QualifyData(uint32_t seg, uint32_t selector, const X86Segment& ldtr, uint32_t cpl,
                               Loaded* out) const {
    if ((selector & Loader::kSelectorIndex) == 0u) {
        if (seg == kX86Ss) Fault("#TS", selector, "SS selector of the new task is null");
        out->seg[seg] = X86Segment{selector, 0u, 0u, 0u};
        return;
    }
    Loader::Descriptor d{};
    if (!loader_->Read(selector, ldtr, &d)) Fault("#TS", selector, "segment selector outside its table");
    const Loader::Refusal refusal = Loader::DataRefusal(seg, selector, d.high, cpl);
    if (refusal.why != nullptr) {
        Fault(refusal.not_present ? Loader::NotPresentException(seg) : "#TS", selector, refusal.why);
    }
    out->desc[seg]      = d;
    out->described[seg] = true;
    out->seg[seg]       = Loader::Cache(selector, d);
}

X86TaskState::Loaded X86TaskState::Qualify(const Image& image, uint32_t eflags) const {
    Loaded loaded{};
    QualifyLdt(image.ldt, &loaded.ldtr);
    if ((eflags & kX86EflagsVm) != 0u) {
        for (uint32_t s = 0; s < kX86NumSeg; ++s) {
            loaded.seg[s] = X86V86Segment(image.sel[s]);
        }
        return loaded;
    }
    const uint32_t cpl = image.sel[kX86Cs] & Loader::kSelectorRpl;
    QualifyCode(image, loaded.ldtr, cpl, &loaded);
    for (const X86SegReg seg : kDataSegments) QualifyData(seg, image.sel[seg], loaded.ldtr, cpl, &loaded);
    return loaded;
}

void X86TaskState::SaveCurrent(Source source, uint32_t return_eip) const {
    const X86CpuState& s      = *cpu_->State();
    const uint32_t     base   = s.tr.base;
    const uint32_t     eflags = X86Flags::Current(s) & (source == Source::kIret ? ~kX86EflagsNt : ~0u);
    if ((s.tr.attributes & kType32) != 0u) {
        const auto dword = X86MemoryAccess::kStore[kDwordAccess];
        dword(base + k32Eip, return_eip, mem_);
        dword(base + k32Eflags, eflags, mem_);
        for (uint32_t i = 0; i < kX86NumGpr; ++i) dword(base + k32Gpr + i * 4u, s.gpr[i], mem_);
        for (uint32_t i = 0; i < kX86NumSeg; ++i) dword(base + k32Seg + i * 4u, s.seg[i].selector & kLow16, mem_);
        return;
    }
    const auto word = X86MemoryAccess::kStore[kWordAccess];
    word(base + k16Ip, return_eip, mem_);
    word(base + k16Flags, eflags, mem_);
    for (uint32_t i = 0; i < kX86NumGpr; ++i) word(base + k16Gpr + i * 2u, s.gpr[i], mem_);
    for (uint32_t i = 0; i < k16SegCount; ++i) word(base + k16Seg + i * 2u, s.seg[i].selector, mem_);
}

void X86TaskState::SetBusy(uint32_t selector, bool busy) const {
    const uint32_t linear = cpu_->State()->gdtr.base + (selector & Loader::kSelectorOffset) + kHighWordOffset;
    const uint32_t high   = X86MemoryAccess::kLoad[kDwordAccess](linear, mem_);
    X86MemoryAccess::kStore[kDwordAccess](linear, busy ? high | kHighBusy : high & ~kHighBusy, mem_);
}

void X86TaskState::Commit(const Image& image, const Loaded& loaded, uint32_t eflags, uint32_t selector,
                          const X86Segment& tss) {
    for (uint32_t i = 0; i < kX86NumSeg; ++i) {
        if (loaded.described[i]) loader_->MarkAccessed(loaded.desc[i]);
    }
    X86CpuState& s = *cpu_->State();
    s.cr0 |= kX86Cr0Ts;
    s.tr = X86Segment{selector, tss.base, tss.limit, tss.attributes | kTypeBusy};
    if (image.tss32) s.cr3 = image.cr3;
    s.ldtr = loaded.ldtr;
    cpu_->SetEflags(eflags);
    for (uint32_t i = 0; i < kX86NumGpr; ++i) s.gpr[i] = image.tss32 ? image.gpr[i] : image.gpr[i] | kHigh16;
    for (uint32_t i = 0; i < kX86NumSeg; ++i) s.seg[i] = loaded.seg[i];
    s.dr7 &= ~kDr7LocalEnables;
    s.lip = s.seg[kX86Cs].base + image.eip;
    cpu_->RefreshCodeMode();
}

uint32_t X86TaskState::Switch(Source source, uint32_t selector, const Loader::Descriptor& tss, uint32_t return_eip) {
    const X86CpuState& s     = *cpu_->State();
    const uint32_t     type  = (tss.high >> Loader::kHighTypeShift) & Loader::kSystemType;
    const bool         tss32 = (type & kType32) != 0u;
    const X86Segment   cache = Loader::Cache(selector, tss);
    if ((tss.high & Loader::kHighPresent) == 0u) Fault("#NP", selector, "TSS descriptor not present");
    if (source == Source::kIret && (type & kTypeBusy) == 0u) Fault("#TS", selector, "TSS of the back link not busy");
    if (source != Source::kIret && (type & kTypeBusy) != 0u) Fault("#GP", selector, "TSS descriptor busy");
    if (cache.limit < (tss32 ? kTss32MinLimit : kTss16MinLimit)) Fault("#TS", selector, "TSS limit below its size");
    if (!HoldsTss(s.tr)) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86TaskState: task switch to TSS 0x%04X with no TSS in TR (selector 0x%04X attributes 0x%04X)",
                     selector, s.tr.selector, s.tr.attributes);
    }
    const Image    image  = ReadImage(cache.base, tss32);
    const uint32_t eflags = NewEflags(image, source);
    if (image.trap) Fault("#DB", selector, "T flag of the new TSS is set");
    if ((eflags & kX86EflagsTf) != 0u) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86TaskState: the TSS 0x%04X loads EFLAGS 0x%08X with TF set; single-step traps are not modeled",
                     selector, eflags);
    }
    if ((eflags & kX86EflagsAc) != 0u && (s.cr0 & kX86Cr0Am) != 0u) {
        engine_.Halt(HaltReason::kUnimplemented,
                     "X86TaskState: the TSS 0x%04X loads EFLAGS 0x%08X with AC set and CR0.AM set; alignment checks "
                     "are not modeled",
                     selector, eflags);
    }
    const Loaded loaded = Qualify(image, eflags);
    SaveCurrent(source, return_eip);
    if (source != Source::kCall) SetBusy(s.tr.selector, false);
    if (source == Source::kCall) X86MemoryAccess::kStore[kWordAccess](cache.base, s.tr.selector, mem_);
    if (source != Source::kIret) SetBusy(selector, true);
    Commit(image, loaded, eflags, selector, cache);
    if ((eflags & kX86EflagsVm) != 0u) return kClkToV86Tss;
    return tss32 ? kClkToTss32 : kClkToTss16;
}

uint32_t X86TaskState::Return(uint32_t return_eip) {
    const uint32_t     link = X86MemoryAccess::kLoad[kWordAccess](cpu_->State()->tr.base, mem_);
    Loader::Descriptor tss{};
    if ((link & Loader::kSelectorTable) != 0u || !loader_->Read(link, X86Segment{}, &tss)) {
        Fault("#TS", link, "back link selector outside the GDT");
    }
    if (!IsTss(tss.high)) Fault("#TS", link, "back link names no TSS");
    return Switch(Source::kIret, link, tss, return_eip);
}

}
