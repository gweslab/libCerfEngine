#include "x86_segment_loader.h"

#include <cerfengine/x86/x86_cpu.h>

#include "x86_memory_access.h"

namespace cerfengine {

CERFENGINE_REGISTER(X86SegmentLoader);

namespace {

constexpr uint32_t kDescriptorBytes = 8u;
constexpr uint32_t kHighWordOffset  = 4u;
constexpr uint32_t kAccessedByte    = 5u;
constexpr uint32_t kHighAccessed    = 1u << 8;
constexpr uint32_t kHighDplShift    = 13u;
constexpr uint32_t kPrivilegeMask   = 3u;
constexpr uint32_t kHighLimitMask   = 0x000F0000u;
constexpr uint32_t kHighGranular    = 1u << 23;
constexpr uint32_t kHighBaseMid     = 0x000000FFu;
constexpr uint32_t kHighBaseTop     = 0xFF000000u;
constexpr uint32_t kTypeByteMask    = 0xFFu;
constexpr uint32_t kAttributeMask   = 0xF0FFu;
constexpr uint32_t kLowLimitMask    = 0x0000FFFFu;
constexpr uint32_t kBaseShift       = 16u;
constexpr uint32_t kPageShift       = 12u;
constexpr uint32_t kPageLowBits     = 0xFFFu;
constexpr uint32_t kDwordAccess     = 2u;
constexpr uint32_t kByteAccess      = 0u;

constexpr const char* kSegmentNames[] = {"ES", "CS", "SS", "DS", "FS", "GS"};

}

void X86SegmentLoader::OnReady() {
    cpu_ = &engine_.Get<X86Cpu>();
    mem_ = &engine_.Get<X86MemoryAccess>();
}

void X86SegmentLoader::Fault(const char* exception, uint32_t seg, uint32_t selector, const char* why) const {
    engine_.Halt(HaltReason::kUnimplemented,
                 "X86SegmentLoader: loading %s with selector 0x%04X raises %s (%s), whose delivery is not modeled",
                 kSegmentNames[seg], selector, exception, why);
}

bool X86SegmentLoader::Read(uint32_t selector, const X86Segment& ldt, Descriptor* d) const {
    const X86TableRegister& gdt    = cpu_->State()->gdtr;
    const bool              local  = (selector & kSelectorTable) != 0u;
    const uint32_t          base   = local ? ldt.base : gdt.base;
    const uint32_t          limit  = local ? ldt.limit : gdt.limit;
    const uint32_t          offset = selector & kSelectorOffset;
    if (offset + kDescriptorBytes - 1u > limit) return false;
    const auto load = X86MemoryAccess::kLoad[kDwordAccess];
    d->linear       = base + offset;
    d->low          = load(d->linear, mem_);
    d->high         = load(d->linear + kHighWordOffset, mem_);
    return true;
}

uint32_t X86SegmentLoader::Dpl(uint32_t high) { return (high >> kHighDplShift) & kPrivilegeMask; }

X86SegmentLoader::Refusal X86SegmentLoader::DataRefusal(uint32_t seg, uint32_t selector, uint32_t high, uint32_t cpl) {
    const uint32_t rpl  = selector & kSelectorRpl;
    const uint32_t dpl  = Dpl(high);
    const bool     code = (high & kHighCode) != 0u;
    if ((high & kHighNotSystem) == 0u) return {"system descriptor", false};
    if (seg == kX86Ss) {
        if (rpl != cpl) return {"RPL differs from CPL", false};
        if (code || (high & kHighWriteRead) == 0u) return {"not a writable data segment", false};
        if (dpl != cpl) return {"DPL differs from CPL", false};
        if ((high & kHighPresent) == 0u) return {"segment not present", true};
        return {nullptr, false};
    }
    if (code && (high & kHighWriteRead) == 0u) return {"execute-only code segment", false};
    const bool conforming = code && (high & kHighConform) != 0u;
    if (!conforming && (rpl > dpl || cpl > dpl)) return {"RPL or CPL above the DPL", false};
    if ((high & kHighPresent) == 0u) return {"segment not present", true};
    return {nullptr, false};
}

const char* X86SegmentLoader::NotPresentException(uint32_t seg) { return seg == kX86Ss ? "#SS" : "#NP"; }

void X86SegmentLoader::MarkAccessed(const Descriptor& d) const {
    if ((d.high & kHighAccessed) != 0u) return;
    const uint32_t type = ((d.high | kHighAccessed) >> kHighTypeShift) & kTypeByteMask;
    X86MemoryAccess::kStore[kByteAccess](d.linear + kAccessedByte, type, mem_);
}

X86Segment X86SegmentLoader::Cache(uint32_t selector, const Descriptor& d) {
    const uint32_t base = (d.low >> kBaseShift) | ((d.high & kHighBaseMid) << kBaseShift) | (d.high & kHighBaseTop);
    uint32_t       limit = (d.low & kLowLimitMask) | (d.high & kHighLimitMask);
    if ((d.high & kHighGranular) != 0u) limit = (limit << kPageShift) | kPageLowBits;
    const uint32_t accessed = (d.high & kHighNotSystem) != 0u ? kHighAccessed : 0u;
    return X86Segment{selector, base, limit, ((d.high | accessed) >> kHighTypeShift) & kAttributeMask};
}

void CERFENGINE_CDECL X86SegmentLoader::LoadProtected(X86SegmentLoader* self, uint32_t seg, uint32_t selector) {
    X86CpuState& s = *self->cpu_->State();
    selector &= kSelectorMask;
    if ((selector & kSelectorIndex) == 0u) {
        if (seg == kX86Ss) self->Fault("#GP", seg, selector, "null selector");
        s.seg[seg] = X86Segment{selector, 0u, 0u, 0u};
        self->cpu_->RefreshCodeMode();
        return;
    }
    Descriptor d{};
    if (!self->Read(selector, s.ldtr, &d)) self->Fault("#GP", seg, selector, "index beyond the descriptor table limit");
    const Refusal refusal = DataRefusal(seg, selector, d.high, self->cpu_->Cpl());
    if (refusal.why != nullptr) {
        self->Fault(refusal.not_present ? NotPresentException(seg) : "#GP", seg, selector, refusal.why);
    }
    self->MarkAccessed(d);
    s.seg[seg] = Cache(selector, d);
    self->cpu_->RefreshCodeMode();
}

}
