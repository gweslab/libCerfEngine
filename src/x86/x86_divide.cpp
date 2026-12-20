#include "x86_divide.h"

#include "x86_flags.h"

namespace cerfengine {

namespace {

constexpr uint32_t kByteBits        = 8u;
constexpr uint32_t kWordBits        = 16u;
constexpr uint32_t kDwordBits       = 32u;
constexpr uint32_t kWordMask        = 0xFFFFu;
constexpr uint32_t kByteDivideFlags =kX86EflagsOf | kX86EflagsSf | kX86EflagsZf | kX86EflagsAf | kX86EflagsPf;

void SetLow(uint32_t& reg, uint32_t value, uint32_t mask) { reg = (reg & ~mask) | (value & mask); }

uint64_t Dividend(const X86CpuState& s, uint32_t width) {
    const uint32_t eax = s.gpr[kX86Eax];
    const uint32_t edx = s.gpr[kX86Edx];
    if (width == 1u) return eax & kWordMask;
    if (width == 2u) return ((edx & kWordMask) << kWordBits) | (eax & kWordMask);
    return (uint64_t{edx} << kDwordBits) | eax;
}

}

uint32_t CERFENGINE_CDECL X86Divide::Unsigned(X86CpuState* s, uint32_t divisor, uint32_t width) {
    const uint32_t mask = X86SizeMask(width);
    const uint32_t d    = divisor & mask;
    if (d == 0u) return kDivideError;
    const uint64_t dividend = Dividend(*s, width);
    const uint64_t quotient = dividend / d;
    if (quotient > mask) return kDivideError;
    const uint32_t q = static_cast<uint32_t>(quotient);
    const uint32_t r = static_cast<uint32_t>(dividend % d);
    if (width == 1u) {
        SetLow(s->gpr[kX86Eax], (r << kByteBits) | q, kWordMask);
    } else {
        SetLow(s->gpr[kX86Eax], q, mask);
        SetLow(s->gpr[kX86Edx], r, mask);
    }
    if (width == 1u) {
        s->eflags = (s->eflags & ~kX86EflagsArith) | kByteDivideFlags;
    } else {
        s->cc_op  = X86CcOp(X86CcKind::kLogic, width);
        s->cc_dst = q;
        s->eflags = X86Flags::Current(*s);
    }
    s->cc_op = kX86CcOpEflags;
    return kDone;
}

}
