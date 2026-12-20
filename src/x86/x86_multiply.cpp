#include "x86_multiply.h"

#include "x86_flags.h"

namespace cerfengine {

namespace {

constexpr uint32_t kByteBits      = 8u;
constexpr uint32_t kWordMask      = 0xFFFFu;
constexpr uint32_t kOverflowFlags = kX86EflagsCf | kX86EflagsOf;

void SetLow(uint32_t& reg, uint32_t value, uint32_t mask) { reg = (reg & ~mask) | (value & mask); }

}

void CERFENGINE_CDECL X86Multiply::Unsigned(X86CpuState* s, uint32_t multiplier, uint32_t width) {
    const uint32_t mask    = X86SizeMask(width);
    const uint64_t product = uint64_t{s->gpr[kX86Eax] & mask} * (multiplier & mask);
    const uint64_t upper   = product >> (width * kByteBits);
    if (width == 1u) {
        SetLow(s->gpr[kX86Eax], static_cast<uint32_t>(product), kWordMask);
    } else {
        SetLow(s->gpr[kX86Eax], static_cast<uint32_t>(product), mask);
        SetLow(s->gpr[kX86Edx], static_cast<uint32_t>(upper), mask);
    }
    const uint32_t eflags = X86Flags::Current(*s) & ~kOverflowFlags;
    s->eflags             = upper != 0u ? eflags | kOverflowFlags : eflags;
    s->cc_op              = kX86CcOpEflags;
}

}
