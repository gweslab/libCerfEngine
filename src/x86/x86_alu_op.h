#pragma once

#include <cstdint>

namespace cerfengine {

enum X86AluOp : uint8_t {
    kX86AluAdd,
    kX86AluOr,
    kX86AluAdc,
    kX86AluSbb,
    kX86AluAnd,
    kX86AluSub,
    kX86AluXor,
    kX86AluCmp,
};

}
