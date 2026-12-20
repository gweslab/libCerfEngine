#pragma once

#include <cstdint>

#include "../x86_flags.h"
#include "x86_ir_context.h"

namespace cerfengine {

enum X86Condition : uint8_t {
    kX86CondOverflow  = 0x0u,
    kX86CondBelow     = 0x2u,
    kX86CondZero      = 0x4u,
    kX86CondBelowEq   = 0x6u,
    kX86CondSign      = 0x8u,
    kX86CondParity    = 0xAu,
    kX86CondLess      = 0xCu,
    kX86CondLessEq    = 0xEu,
    kX86CondNegateBit = 0x1u,
};

struct X86IrCond {
    enum class Kind : uint8_t { kRef, kFalse, kTrue };
    Kind        kind;
    cerfir::Ref ref;
    bool        inverted;
};

void        X86IrSetFlags(X86IrContext& c, X86CcKind kind, uint8_t width, cerfir::Ref res, cerfir::Ref src,
                          cerfir::Ref src2);
cerfir::Ref X86IrEflags(X86IrContext& c);
void        X86IrFaultIfCplAboveIopl(X86IrContext& c, X86Untranslated reason);
cerfir::Ref X86IrCarry(X86IrContext& c);
X86IrCond   X86IrCondition(X86IrContext& c, uint8_t cc);

}
