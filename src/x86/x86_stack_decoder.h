#pragma once

#include <cstdint>

#include "x86_decoded_insn.h"

namespace cerfengine {

constexpr uint8_t kX86StackRegister  = 0u;
constexpr uint8_t kX86StackSegment   = 1u;
constexpr uint8_t kX86StackRm        = 2u;
constexpr uint8_t kX86StackImmediate = 3u;
constexpr uint8_t kX86PushAll        = 0u;
constexpr uint8_t kX86PopAll         = 1u;
constexpr uint8_t kX86PushFlags      = 0u;
constexpr uint8_t kX86PopFlags       = 1u;

struct X86StackDecoder {
    static bool Handles(uint8_t op);
    static bool HandlesTwoByte(uint8_t op);
    static bool OneByte(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d);
    static void TwoByte(uint8_t op, X86DecodedInsn& d);
    static void PushRm(X86DecodedInsn& d);
};

}
