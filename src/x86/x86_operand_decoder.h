#pragma once

#include <cstdint>

#include "x86_decoded_insn.h"

namespace cerfengine {

struct X86OperandDecoder {
    static bool Modrm(const X86InsnBytes& bytes, uint32_t& at, X86DecodedInsn& d);
    static bool Offset(const X86InsnBytes& bytes, uint32_t& at, X86DecodedInsn& d);
    static bool Imm(const X86InsnBytes& bytes, uint32_t& at, uint32_t size, uint32_t* out);
    static bool    ImmSext8(const X86InsnBytes& bytes, uint32_t& at, uint32_t* out);
    static uint8_t Width(uint8_t op, const X86DecodedInsn& d);
    static uint8_t RmCycles(const X86DecodedInsn& d, bool writes_rm);
};

}
