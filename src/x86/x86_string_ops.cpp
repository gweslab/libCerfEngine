#include "x86_string_ops.h"

#include <algorithm>
#include <cstring>

#include <cerfengine/byte_order.h>
#include <cerfengine/cycle_deadline.h>
#include <cerfengine/x86/x86_cpu.h>
#include <cerfengine/x86/x86_cpu_state.h>
#include "x86_flags.h"
#include "x86_memory_access.h"
#include "x86_segment_rules.h"

namespace cerfengine {

CERFENGINE_REGISTER(X86StringOps);

namespace {

constexpr uint32_t kPageBytes      = 0x1000u;
constexpr uint32_t kPageOffsetMask = kPageBytes - 1u;

struct Cost {
    uint32_t setup;
    uint32_t element;
};

constexpr Cost kCosts[]         = {{3u, 1u}, {1u, 4u}, {0u, 3u}, {7u, 1u}, {1u, 4u}};
constexpr Cost kFindMatchCompare = {2u, 4u};

uint32_t WidthIndex(uint32_t width) { return width == 1u ? 0u : width == 2u ? 1u : 2u; }

bool Interrupted(const X86CpuState& s) {
    return s.chain_exit_request != 0u || CycleDeadlineReached(s.guest_cycle_counter, s.guest_cycle_deadline);
}

uint32_t LoadHost(const uint8_t* p, uint32_t width) {
    if (width == 4u) return le::U32(p);
    if (width == 2u) return le::U16(p);
    return p[0];
}

void StoreHost(uint8_t* p, uint32_t width, uint32_t value) {
    if (width == 4u) {
        le::Put32(p, value);
    } else if (width == 2u) {
        le::Put16(p, static_cast<uint16_t>(value));
    } else {
        p[0] = static_cast<uint8_t>(value);
    }
}

void Fill(uint8_t* host, uint32_t run, uint32_t width, uint32_t value) {
    if (width == 1u) {
        std::memset(host, static_cast<int>(value), run);
        return;
    }
    for (uint32_t i = 0; i < run; ++i) StoreHost(host + i * width, width, value);
}

}

void X86StringOps::OnReady() {
    memory_    = &engine_.Get<X86MemoryAccess>();
    cpu_state_ = engine_.Get<X86Cpu>().State();
}

uint32_t CERFENGINE_CDECL X86StringOps::Run(X86StringOps* ops, uint32_t form) { return ops->Execute(Decode(form)); }

X86StringOps::Shape X86StringOps::Decode(uint32_t form) {
    return Shape{static_cast<Operation>(form & kOperationMask),
                 static_cast<Repeat>((form >> kRepeatShift) & kRepeatMask),
                 (form >> kWidthShift) & kWidthMask,
                 (form & kAddress32) != 0u ? ~0u : kX86Offset16Mask,
                 (form >> kSourceShift) & kSourceMask,
                 0u};
}

bool X86StringOps::Down() const { return (cpu_state_->eflags & kX86EflagsDf) != 0u; }

uint32_t X86StringOps::Execute(Shape f) {
    X86CpuState& s = *cpu_state_;
    if (f.repeat == Repeat::kNone) {
        Step(f, 1u);
        return kDone;
    }
    const bool resumed = s.string_resume != 0u && s.string_resume_lip == s.lip;
    s.string_resume    = 0u;
    const uint32_t count = s.gpr[kX86Ecx] & f.index_mask;
    if (count == 0u) return kDone;
    ChargeSetup(f, resumed, count);
    for (bool first = true;; first = false) {
        if (!first && Interrupted(s)) {
            s.string_resume     = 1u;
            s.string_resume_lip = s.lip;
            return kYield;
        }
        if (!Step(f, Budget(f)) || (s.gpr[kX86Ecx] & f.index_mask) == 0u) return kDone;
    }
}

void X86StringOps::ChargeSetup(Shape& f, bool resumed, uint32_t count) {
    X86CpuState& s    = *cpu_state_;
    const bool   find = f.op == Operation::kCompare && f.repeat == Repeat::kWhileNotEqual;
    const Cost   cost = find ? kFindMatchCompare : kCosts[static_cast<uint32_t>(f.op)];
    f.element_cycles  = f.op == Operation::kMove && !resumed && count == 1u ? 0u : cost.element;
    if (resumed) {
        s.guest_cycle_counter -= BaseCycles(f.op, true);
        return;
    }
    s.guest_cycle_counter += cost.setup;
}

uint32_t X86StringOps::Budget(const Shape& f) const {
    const int32_t  left = static_cast<int32_t>(cpu_state_->guest_cycle_deadline - cpu_state_->guest_cycle_counter);
    const uint32_t per  = std::max(f.element_cycles, 1u);
    return left <= 0 ? 1u : 1u + static_cast<uint32_t>(left) / per;
}

bool X86StringOps::Step(const Shape& f, uint32_t wanted) {
    const X86CpuState& s = *cpu_state_;
    CheckTypes(f);
    const uint32_t si  = s.gpr[kX86Esi] & f.index_mask;
    const uint32_t di  = s.gpr[kX86Edi] & f.index_mask;
    const uint32_t acc = s.gpr[kX86Eax] & X86SizeMask(f.width);
    if (f.repeat != Repeat::kNone) wanted = std::min(wanted, s.gpr[kX86Ecx] & f.index_mask);
    const uint32_t run   = RunLength(f, si, di, wanted);
    bool           holds = true;
    uint32_t       done  = run == 0u ? 0u : HostRun(f, si, di, run, acc, &holds);
    if (done == 0u) {
        holds = Element(f, si, di, acc);
        done  = 1u;
    }
    Advance(f, done);
    return holds;
}

uint32_t X86StringOps::Low(const Shape& f, uint32_t off, uint32_t run) const {
    return Down() ? off - (run - 1u) * f.width : off;
}

uint32_t X86StringOps::SideRoom(const Shape& f, uint32_t seg, uint32_t off) const {
    const uint32_t w    = f.width;
    const uint32_t page = (cpu_state_->seg[seg].base + off) & kPageOffsetMask;
    if (page + w > kPageBytes) return 0u;
    const uint64_t room = Down() ? std::min(page, off) / w + 1u
                                 : std::min<uint64_t>((kPageBytes - page) / w, (uint64_t{f.index_mask} - off) / w + 1u);
    return static_cast<uint32_t>(room);
}

uint32_t X86StringOps::RunLength(const Shape& f, uint32_t si, uint32_t di, uint32_t wanted) const {
    const X86CpuState& s = *cpu_state_;
    uint32_t           n = wanted;
    if (UsesSource(f)) n = std::min(n, SideRoom(f, f.source, si));
    if (UsesDestination(f)) n = std::min(n, SideRoom(f, kX86Es, di));
    if (n == 0u) return 0u;
    const uint32_t bytes = n * f.width;
    if (UsesSource(f) &&
        X86SegmentRules::Outside(s.code_mode, f.source, s.seg[f.source].limit, Low(f, si, n), bytes)) {
        return 0u;
    }
    if (UsesDestination(f) &&
        X86SegmentRules::Outside(s.code_mode, kX86Es, s.seg[kX86Es].limit, Low(f, di, n), bytes)) {
        return 0u;
    }
    return n;
}

uint32_t X86StringOps::HostRun(const Shape& f, uint32_t si, uint32_t di, uint32_t run, uint32_t acc, bool* holds) {
    const X86CpuState& s     = *cpu_state_;
    const bool         down  = Down();
    const uint32_t     w     = f.width;
    const uint32_t     bytes = run * w;
    const uint8_t*     src   = nullptr;
    if (UsesSource(f)) {
        src = memory_->HostReadRun(s.seg[f.source].base + Low(f, si, run));
        if (src == nullptr) return 0u;
    }
    const uint32_t destination = s.seg[kX86Es].base + Low(f, di, run);
    if (f.op == Operation::kLoad) {
        WriteAccumulator(f, LoadHost(src + (down ? 0u : run - 1u) * w, w));
        return run;
    }
    if (f.op == Operation::kScan || f.op == Operation::kCompare) {
        const uint8_t* host = memory_->HostReadRun(destination);
        if (host == nullptr) return 0u;
        const uint32_t mask       = X86SizeMask(w);
        const bool     want_equal = f.repeat != Repeat::kWhileNotEqual;
        uint32_t       left       = acc;
        uint32_t       value      = 0u;
        uint32_t       i          = 0u;
        do {
            const uint32_t at = (down ? run - 1u - i : i) * w;
            if (src != nullptr) left = LoadHost(src + at, w);
            value = LoadHost(host + at, w);
            ++i;
        } while (i < run && (((left - value) & mask) == 0u) == want_equal);
        *holds = Compared(f, left, value);
        return i;
    }
    uint8_t* host = memory_->HostWriteRun(destination, bytes);
    if (host == nullptr) return 0u;
    if (f.op == Operation::kStore) {
        Fill(host, run, w, acc);
        return run;
    }
    for (uint32_t i = 0; i < run; ++i) {
        const uint32_t at = (down ? run - 1u - i : i) * w;
        StoreHost(host + at, w, LoadHost(src + at, w));
    }
    return run;
}

bool X86StringOps::Element(const Shape& f, uint32_t si, uint32_t di, uint32_t acc) {
    const X86CpuState& s = *cpu_state_;
    if (UsesSource(f)) CheckLimit(f, f.source, si, f.width);
    if (UsesDestination(f)) CheckLimit(f, kX86Es, di, f.width);
    const uint32_t w           = WidthIndex(f.width);
    const uint32_t source      = s.seg[f.source].base + si;
    const uint32_t destination = s.seg[kX86Es].base + di;
    switch (f.op) {
    case Operation::kStore:
        X86MemoryAccess::kStore[w](destination, acc, memory_);
        return true;
    case Operation::kScan:
        return Compared(f, acc, X86MemoryAccess::kLoad[w](destination, memory_));
    case Operation::kLoad:
        WriteAccumulator(f, X86MemoryAccess::kLoad[w](source, memory_));
        return true;
    case Operation::kCompare: {
        const uint32_t left = X86MemoryAccess::kLoad[w](source, memory_);
        return Compared(f, left, X86MemoryAccess::kLoad[w](destination, memory_));
    }
    default:
        X86MemoryAccess::kStore[w](destination, X86MemoryAccess::kLoad[w](source, memory_), memory_);
        return true;
    }
}

bool X86StringOps::Compared(const Shape& f, uint32_t left, uint32_t right) {
    X86CpuState&   s      = *cpu_state_;
    const uint32_t result = (left - right) & X86SizeMask(f.width);
    s.cc_op               = X86CcOp(X86CcKind::kSub, f.width);
    s.cc_dst              = result;
    s.cc_src              = right;
    return (result == 0u) == (f.repeat != Repeat::kWhileNotEqual);
}

void X86StringOps::WriteAccumulator(const Shape& f, uint32_t value) {
    uint32_t&      eax  = cpu_state_->gpr[kX86Eax];
    const uint32_t mask = X86SizeMask(f.width);
    eax                 = (eax & ~mask) | (value & mask);
}

void X86StringOps::Advance(const Shape& f, uint32_t elements) {
    X86CpuState&   s    = *cpu_state_;
    const uint32_t m    = f.index_mask;
    const uint32_t step = elements * f.width;
    const bool     down = Down();
    for (const uint32_t reg : {kX86Esi, kX86Edi}) {
        if ((reg == kX86Esi && !UsesSource(f)) || (reg == kX86Edi && !UsesDestination(f))) continue;
        uint32_t& index = s.gpr[reg];
        index           = (index & ~m) | ((down ? index - step : index + step) & m);
    }
    if (f.repeat == Repeat::kNone) return;
    uint32_t& cx = s.gpr[kX86Ecx];
    cx           = (cx & ~m) | ((cx - elements) & m);
    s.guest_cycle_counter += elements * f.element_cycles;
}

void X86StringOps::CheckTypes(const Shape& f) const {
    const X86CpuState& s = *cpu_state_;
    const bool source    = UsesSource(f) && X86SegmentRules::Forbidden(s.code_mode, f.source, false);
    if (!source && !(UsesDestination(f) && X86SegmentRules::Forbidden(s.code_mode, kX86Es, WritesDestination(f)))) {
        return;
    }
    const uint32_t seg = source ? f.source : static_cast<uint32_t>(kX86Es);
    engine_.Halt(HaltReason::kUnimplemented,
                 "X86StringOps: %s through segment %u (selector 0x%04X) is forbidden by its segment type (#GP "
                 "delivery is not modeled)",
                 source || !WritesDestination(f) ? "a read" : "a write", seg, s.seg[seg].selector);
}

void X86StringOps::CheckLimit(const Shape& f, uint32_t seg, uint32_t off, uint32_t bytes) const {
    const X86CpuState& s = *cpu_state_;
    if (!X86SegmentRules::Outside(s.code_mode, seg, s.seg[seg].limit, off, bytes)) return;
    engine_.Halt(HaltReason::kUnimplemented,
                 "X86StringOps: %u-byte string element at offset 0x%08X lies outside the limit 0x%08X of segment %u "
                 "(#GP/#SS delivery is not modeled)",
                 f.width, off, s.seg[seg].limit, seg);
}

}
