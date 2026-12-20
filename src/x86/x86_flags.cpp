#include "x86_flags.h"

namespace cerfengine {

namespace {

constexpr uint32_t kAdjustBit = 0x10u;
constexpr uint32_t kLowByte   = 0xFFu;

uint32_t Parity(uint32_t value) {
    uint32_t v = value & kLowByte;
    v ^= v >> 4u;
    v ^= v >> 2u;
    v ^= v >> 1u;
    return (v & 1u) == 0u ? kX86EflagsPf : 0u;
}

uint32_t ResultFlags(uint32_t res, uint32_t sign) {
    uint32_t f = Parity(res);
    if (res == 0u) f |= kX86EflagsZf;
    if ((res & sign) != 0u) f |= kX86EflagsSf;
    return f;
}

uint32_t Adjust(uint32_t a, uint32_t b, uint32_t res) { return (a ^ b ^ res) & kAdjustBit ? kX86EflagsAf : 0u; }

uint32_t AddOverflow(uint32_t a, uint32_t b, uint32_t res, uint32_t sign) {
    return (~(a ^ b) & (a ^ res) & sign) != 0u ? kX86EflagsOf : 0u;
}

uint32_t SubOverflow(uint32_t a, uint32_t b, uint32_t res, uint32_t sign) {
    return ((a ^ b) & (a ^ res) & sign) != 0u ? kX86EflagsOf : 0u;
}

}

uint32_t X86Flags::Arith(const X86CpuState& s) {
    const uint32_t op   = s.cc_op;
    const uint32_t size = X86CcBits(op) / 8u;
    const uint32_t mask = X86SizeMask(size);
    const uint32_t sign = X86SizeSign(size);
    const uint32_t res  = s.cc_dst & mask;
    const uint32_t src  = s.cc_src & mask;
    const uint32_t cin  = s.cc_src2 & 1u;
    switch (X86CcKindOf(op)) {
    case X86CcKind::kEflags:
        break;
    case X86CcKind::kAdd: {
        const uint32_t a = (res - src) & mask;
        return ResultFlags(res, sign) | (res < src ? kX86EflagsCf : 0u) | Adjust(a, src, res) |
               AddOverflow(a, src, res, sign);
    }
    case X86CcKind::kAdc: {
        const uint32_t a     = (res - src - cin) & mask;
        const bool     carry = cin != 0u ? res <= src : res < src;
        return ResultFlags(res, sign) | (carry ? kX86EflagsCf : 0u) | Adjust(a, src, res) |
               AddOverflow(a, src, res, sign);
    }
    case X86CcKind::kSub: {
        const uint32_t a = (res + src) & mask;
        return ResultFlags(res, sign) | (a < src ? kX86EflagsCf : 0u) | Adjust(a, src, res) |
               SubOverflow(a, src, res, sign);
    }
    case X86CcKind::kSbb: {
        const uint32_t a      = (res + src + cin) & mask;
        const bool     borrow = cin != 0u ? a <= src : a < src;
        return ResultFlags(res, sign) | (borrow ? kX86EflagsCf : 0u) | Adjust(a, src, res) |
               SubOverflow(a, src, res, sign);
    }
    case X86CcKind::kLogic:
        return ResultFlags(res, sign);
    case X86CcKind::kInc: {
        const uint32_t a = (res - 1u) & mask;
        return ResultFlags(res, sign) | (cin != 0u ? kX86EflagsCf : 0u) | Adjust(a, 1u, res) |
               (res == sign ? kX86EflagsOf : 0u);
    }
    case X86CcKind::kDec: {
        const uint32_t a = (res + 1u) & mask;
        return ResultFlags(res, sign) | (cin != 0u ? kX86EflagsCf : 0u) | Adjust(a, 1u, res) |
               (res == sign - 1u ? kX86EflagsOf : 0u);
    }
    case X86CcKind::kShl:
        return ResultFlags(res, sign) | ((src & sign) != 0u ? kX86EflagsCf : 0u) |
               (((src ^ res) & sign) != 0u ? kX86EflagsOf : 0u);
    case X86CcKind::kShr:
    case X86CcKind::kSar:
        return ResultFlags(res, sign) | ((src & 1u) != 0u ? kX86EflagsCf : 0u) |
               (((src ^ res) & sign) != 0u ? kX86EflagsOf : 0u);
    }
    return s.eflags & kX86EflagsArith;
}

uint32_t CERFENGINE_CDECL X86Flags::Materialize(X86CpuState* s) {
    s->eflags = Current(*s);
    s->cc_op  = kX86CcOpEflags;
    return s->eflags;
}

}
