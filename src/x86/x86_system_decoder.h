#pragma once

#include <cstdint>

#include "x86_decoded_insn.h"

namespace cerfengine {

struct X86SystemDecoder {
    static bool HandlesTwoByte(uint8_t op);
    static void TwoByte(uint8_t op, X86DecodedInsn& d);
};

}
