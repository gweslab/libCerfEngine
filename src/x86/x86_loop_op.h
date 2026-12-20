#pragma once

#include <cstdint>

namespace cerfengine {

enum X86LoopOp : uint8_t {
    kX86LoopNe,
    kX86LoopE,
    kX86Loop,
    kX86Jcxz,
};

}
