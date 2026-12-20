#include "x86_prefix_decoder.h"

#include <cerfengine/x86/x86_cpu_state.h>

namespace cerfengine {

namespace {

constexpr uint8_t kPrefixLock        = 0xF0u;
constexpr uint8_t kPrefixOperandSize = 0x66u;
constexpr uint8_t kPrefixAddressSize = 0x67u;

struct SegmentPrefix {
    uint8_t byte;
    uint8_t segment;
};

constexpr SegmentPrefix kSegmentPrefixes[] = {
    {0x26u, kX86Es}, {0x2Eu, kX86Cs}, {0x36u, kX86Ss}, {0x3Eu, kX86Ds}, {0x64u, kX86Fs}, {0x65u, kX86Gs},
};

}

void X86PrefixDecoder::NoteGroup(bool& seen, X86DecodedInsn& d) {
    if (seen) d.redundant_prefix = 1u;
    seen = true;
}

bool X86PrefixDecoder::Take(uint8_t byte, X86DecodedInsn& d) {
    switch (byte) {
    case kPrefixLock:
        NoteGroup(instruction_, d);
        d.lock = 1u;
        return true;
    case kRepne:
    case kRep:
        NoteGroup(instruction_, d);
        d.repeat = byte;
        return true;
    case kPrefixOperandSize:
        NoteGroup(operand_size_, d);
        d.operand_size = d.operand_size == 4u ? 2u : 4u;
        return true;
    case kPrefixAddressSize:
        NoteGroup(address_size_, d);
        d.address_size = d.address_size == 4u ? 2u : 4u;
        return true;
    default:
        break;
    }
    for (const SegmentPrefix& s : kSegmentPrefixes) {
        if (byte != s.byte) continue;
        NoteGroup(segment_, d);
        d.segment = s.segment;
        return true;
    }
    return false;
}

}
