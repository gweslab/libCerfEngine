#include "x86_group3_decoder.h"

#include "x86_operand_decoder.h"

namespace cerfengine {

namespace {

constexpr uint8_t kGroup3Test = 0u;
constexpr uint8_t kGroup3Not  = 2u;
constexpr uint8_t kGroup3Neg  = 3u;
constexpr uint8_t kGroup3Mul  = 4u;
constexpr uint8_t kGroup3Div  = 6u;

constexpr uint8_t kClkMulByteWord = 11u;
constexpr uint8_t kClkMulDword    = 10u;
constexpr uint8_t kClkDivByte  = 17u;
constexpr uint8_t kClkDivWord  = 25u;
constexpr uint8_t kClkDivDword = 41u;

}

bool X86Group3Decoder::Decode(const X86InsnBytes& bytes, uint32_t& at, uint8_t op, X86DecodedInsn& d) {
    d.width = X86OperandDecoder::Width(op, d);
    if (!X86OperandDecoder::Modrm(bytes, at, d)) return false;
    switch (d.reg) {
    case kGroup3Test:
        d.kind   = X86InsnKind::kTest;
        d.form   = X86OperandForm::kRmImm;
        d.cycles = X86OperandDecoder::RmCycles(d, false);
        return X86OperandDecoder::Imm(bytes, at, d.width, &d.imm);
    case kGroup3Not:
    case kGroup3Neg:
        d.kind   = d.reg == kGroup3Not ? X86InsnKind::kNot : X86InsnKind::kNeg;
        d.cycles = X86OperandDecoder::RmCycles(d, true);
        return true;
    case kGroup3Mul:
        d.kind   = X86InsnKind::kMultiply;
        d.cycles = d.width == 4u ? kClkMulDword : kClkMulByteWord;
        return true;
    case kGroup3Div:
        d.kind   = X86InsnKind::kDivide;
        d.cycles = d.width == 1u ? kClkDivByte : d.width == 2u ? kClkDivWord : kClkDivDword;
        return true;
    default:
        d.kind = X86InsnKind::kUndecoded;
        return true;
    }
}

}
