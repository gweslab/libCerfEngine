#include "x86_rotate.h"

#include "x86_flags.h"

namespace cerfengine {

namespace {

constexpr uint32_t kByteMask = 0xFFu;

}

uint32_t X86Rotate::Run(const X86CpuState& s, uint32_t value, uint32_t count_op_width, uint32_t* eflags) {
    const uint32_t flags = X86Flags::Current(s);
    const uint32_t count = count_op_width & kCountMask;
    *eflags              = flags;
    if (count == 0u) return value;
    const auto     op    = static_cast<X86RotateOp>((count_op_width >> kOpShift) & kByteMask);
    const uint32_t width = count_op_width >> kWidthShift;
    const uint32_t mask  = X86SizeMask(width);
    const uint32_t top   = width * 8u - 1u;
    uint32_t       v     = value & mask;
    uint32_t       cf    = flags & kX86EflagsCf;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t high = (v >> top) & 1u;
        const uint32_t low  = v & 1u;
        switch (op) {
        case kX86Rol:
            cf = high;
            v  = ((v << 1u) | cf) & mask;
            break;
        case kX86Ror:
            cf = low;
            v  = (v >> 1u) | (cf << top);
            break;
        case kX86Rcl:
            v  = ((v << 1u) | cf) & mask;
            cf = high;
            break;
        case kX86Rcr:
            v  = (v >> 1u) | (cf << top);
            cf = low;
            break;
        }
    }
    const uint32_t msb  = (v >> top) & 1u;
    const bool     left = op == kX86Rol || op == kX86Rcl;
    const uint32_t of   = left ? (msb ^ cf) : (msb ^ ((v >> (top - 1u)) & 1u));
    *eflags             = (flags & ~(kX86EflagsCf | kX86EflagsOf)) | cf | (of != 0u ? kX86EflagsOf : 0u);
    return v;
}

uint32_t CERFENGINE_CDECL X86Rotate::Value(X86CpuState* s, uint32_t value, uint32_t count_op_width) {
    uint32_t eflags = 0u;
    return Run(*s, value, count_op_width, &eflags);
}

void CERFENGINE_CDECL X86Rotate::CommitFlags(X86CpuState* s, uint32_t value, uint32_t count_op_width) {
    uint32_t eflags = 0u;
    Run(*s, value, count_op_width, &eflags);
    s->eflags = eflags;
    s->cc_op  = kX86CcOpEflags;
}

}
