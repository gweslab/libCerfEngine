#pragma once

#include <cstdint>

#include "x86_decoded_insn.h"

namespace cerfengine {

struct X86Group3Decoder {
    static bool Decode(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d);
};

}
