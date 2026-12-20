#pragma once

#include <cstdint>

#include "x86_decoded_insn.h"

namespace cerfengine {

struct X86ControlTransferDecoder {
    static bool Relative(const X86InsnBytes& bytes, uint32_t& at, X86InsnKind kind, uint32_t size, X86DecodedInsn& d);
    static bool FarPointer(const X86InsnBytes& bytes, uint32_t& at, X86InsnKind kind, X86DecodedInsn& d);
    static bool Return(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d);
    static bool Indirect(X86DecodedInsn& d);
    static void InterruptReturn(X86DecodedInsn& d);
};

}
