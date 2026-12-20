#pragma once

#include <cstdint>

#include "x86_decoded_insn.h"

namespace cerfengine {

class X86PrefixDecoder {
public:
    static constexpr uint8_t kRepne = 0xF2u;
    static constexpr uint8_t kRep   = 0xF3u;

    bool Take(uint8_t byte, X86DecodedInsn& d);

private:
    static void NoteGroup(bool& seen, X86DecodedInsn& d);

    bool instruction_  = false;
    bool segment_      = false;
    bool operand_size_ = false;
    bool address_size_ = false;
};

}
